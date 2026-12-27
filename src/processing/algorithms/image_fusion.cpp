// image_fusion.cpp — Phase 11.1
#include "operators/algorithms/image_fusion.h"
#include <array>
#include "operators/algorithms/fusion_quality_report.h"
#include "operators/algorithms/image_enhancement.h"
#include "operators/algorithms/math_utils.h"
#include "operators/algorithms/nodata_utils.h"
#include "platform/radiometric_vocabulary.h"
#include "core/sicnu_logging.h"
#include "data/raster_grid_compat.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "data/raster/gdal_grid_compat.h"
#include "processing/gdal/staged_raster_output.h"
#include <QFile>
#include <gdal.h>

#include <cmath>
#include <algorithm>
#include <numeric>
#include <cstring>

// ---------------------------------------------------------------------------
// Histogram matching (linear: match mean and stddev)
// ---------------------------------------------------------------------------

void ImageFusion::histogramMatch( float *data, size_t n,
                                  const float *ref, size_t refN, float nodata )
{
    if ( n == 0 || refN == 0 )
        return;

    // Compute stats for source and reference using shared utility
    MathUtils::Stats statsS = MathUtils::computeStatsWithNodata(data, n, nodata);
    MathUtils::Stats statsR = MathUtils::computeStatsWithNodata(ref, refN, nodata);

    if ( statsS.validCount == 0 || statsR.validCount == 0 )
        return;

    double meanS = statsS.mean;
    double meanR = statsR.mean;
    // Sample stddev (N-1) to match the streaming seam's StatsAccumulator;
    // MathUtils::computeStatsWithNodata is the population estimator (N) and
    // mis-scaled the match by sqrt((N-1)/N) on small tiles.
    auto sampleStd = []( const MathUtils::Stats &st ) -> double {
        return ( st.validCount > 1 )
            ? st.stddev * std::sqrt( static_cast<double>( st.validCount )
                                     / static_cast<double>( st.validCount - 1 ) )
            : st.stddev;
    };
    double stdS = sampleStd( statsS );
    double stdR = sampleStd( statsR );

    // Linear transform: matched = (data - meanS) * (stdR / stdS) + meanR
    // Guard against near-zero stddev (near-constant data with float jitter)
    double scale = ( stdS > 1e-10 ) ? ( stdR / stdS ) : 1.0;
    for ( size_t i = 0; i < n; ++i )
    {
        if ( sicnu::rs::isNoDataValue( data[i], nodata ) )
            continue;
        data[i] = static_cast<float>( ( data[i] - meanS ) * scale + meanR );
    }
}

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Linear weighted fusion (simplest method)
// ---------------------------------------------------------------------------

QVector<QVector<float>> ImageFusion::linearWeighted(
    const QVector<const float *> &msBands, int nBands,
    const float *panBand, int width, int height, float nodata,
    const QVector<float> &msWeights, float panWeight )
{
    QVector<QVector<float>> result;
    if ( nBands <= 0 || !panBand || width <= 0 || height <= 0 )
        return result;
    // Guard the band list like every sibling kernel does (brovey checks each
    // msBands[b] for null; pcaFusion and gramSchmidt check both null and list
    // length): indexing msBands[b] past the list is QVector OOB (UB), not an
    // empty result (R18-A).
    if ( msBands.size() < nBands )
        return result;
    for (int b = 0; b < nBands; ++b)
        if (!msBands[b])
            return result;
    // Clamp panWeight to [0,1] — the ms weights are clamped below, and the
    // equal-weight default (1 - panWeight) assumes the same domain; an
    // out-of-range panWeight used to flow into the fusion unclamped (R18-A).
    // EN-02-F11: clamp does not intercept NaN — a NaN panWeight would
    // poison every fused pixel while the run still reports success.
    // Non-finite weights carry no physical meaning; fall back to the
    // equal-weight default rather than publishing a NaN product.
    if ( !std::isfinite( panWeight ) )
        panWeight = 0.5f;
    panWeight = std::clamp(panWeight, 0.0f, 1.0f);

    // Build default weights if not provided (equal weight per band)
    QVector<float> weights = msWeights;
    if ( weights.isEmpty() ) {
        weights.resize(nBands);
        float defaultMsWeight = 1.0f - panWeight;
        for (int b = 0; b < nBands; ++b)
            weights[b] = defaultMsWeight;
    } else if ( weights.size() < nBands ) {
        // A non-empty weight list shorter than the band count used to read
        // weights[b] out of bounds below (#677). Pad with the same equal-weight
        // default the empty case uses and report which bands were padded.
        const float defaultMsWeight = 1.0f - panWeight;
        QString paddedBands;
        for ( int b = weights.size(); b < nBands; ++b ) {
            weights.append( defaultMsWeight );
            if ( !paddedBands.isEmpty() )
                paddedBands += QStringLiteral( ", " );
            paddedBands += QString::number( b + 1 );
        }
        SICNU_LOG_WARN( SicnuLogTags::Algorithms,
            QString( "Linear weighted fusion: %1 weights given for %2 bands — "
                     "padded band(s) %3 with default weight %4" )
                .arg( msWeights.size() ).arg( nBands )
                .arg( paddedBands ).arg( defaultMsWeight ) );
    }

    // EN-02-F11: per-element finite check — a NaN/Inf entry in msWeights
    // poisons its whole band while neighboring bands still look fine.
    for ( int b = 0; b < weights.size(); ++b )
        if ( !std::isfinite( weights[b] ) )
            weights[b] = 0.0f;

    SICNU_LOG_INFO( SicnuLogTags::Algorithms,
        QString("Linear weighted fusion: %1 bands, %2x%3, panWeight=%4")
            .arg(nBands).arg(width).arg(height).arg(panWeight) );

    size_t n = static_cast<size_t>(width) * static_cast<size_t>(height);
    result.resize(nBands);

    for (int b = 0; b < nBands; ++b) {
        result[b].resize(n);
        const float *ms = msBands[b];
        float *out = result[b].data();
        float msW = std::clamp(weights[b], 0.0f, 1.0f);

        for (size_t i = 0; i < n; ++i) {
            if (ms[i] == nodata || panBand[i] == nodata ||
                !std::isfinite(ms[i]) || !std::isfinite(panBand[i])) {
                out[i] = nodata;
            } else {
                out[i] = msW * ms[i] + panWeight * panBand[i];
            }
        }
    }

    SICNU_LOG_SUCCESS( SicnuLogTags::Algorithms, "Linear weighted fusion completed" );
    return result;
}

// ---------------------------------------------------------------------------
// Brovey fusion
// ---------------------------------------------------------------------------

QVector<QVector<float>> ImageFusion::brovey(
    const QVector<const float *> &msBands, int nBands,
    const float *panBand, int width, int height, float nodata )
{
    QVector<QVector<float>> result;
    if ( nBands <= 0 || !panBand || width <= 0 || height <= 0 )
        return result;
    // nBands past the list is QVector::operator[] UB in release builds.
    if ( msBands.size() < nBands )
        return result;

    SICNU_LOG_INFO( SicnuLogTags::Algorithms, QString( "Brovey fusion: %1 bands, %2x%3" )
        .arg( nBands ).arg( width ).arg( height ) );

    const size_t n = static_cast<size_t>(width) * height;

    // Compute sum of MS bands per pixel and track validity across all bands
    QVector<float> msSum( n, 0.0f );
    std::vector<bool> validPixel( n, true );
    for ( int b = 0; b < nBands; ++b )
    {
        if ( !msBands[b] )
            return result;
        for ( size_t i = 0; i < n; ++i )
        {
            if ( !validPixel[i] )
                continue;
            if ( msBands[b][i] == nodata || !std::isfinite( msBands[b][i] ) )
            {
                validPixel[i] = false;
            }
            else
            {
                msSum[i] += msBands[b][i];
            }
        }
    }

    // Apply Brovey: fused[i] = (ms[b][i] / msSum[i]) * pan[i]
    result.resize( nBands );
    for ( int b = 0; b < nBands; ++b )
    {
        result[b].resize( n );
        for ( size_t i = 0; i < n; ++i )
        {
            if ( !validPixel[i] ||
                 sicnu::rs::isNoDataValue( panBand[i], nodata ) ||
                 msSum[i] <= 1e-10f )  // negative band sums (negative reflectance) invert signs -> NoData
            {
                result[b][i] = nodata;
            }
            else
            {
                result[b][i] = ( msBands[b][i] / msSum[i] ) * panBand[i];
            }
        }
    }

    return result;
}

// ---------------------------------------------------------------------------
// PCA fusion
// ---------------------------------------------------------------------------

QVector<QVector<float>> ImageFusion::pcaFusion(
    const QVector<const float *> &msBands, int nBands,
    const float *panBand, int width, int height, float nodata )
{
    QVector<QVector<float>> result;
    if ( nBands <= 0 || !panBand || width <= 0 || height <= 0 )
        return result;
    if ( msBands.size() < nBands )
        return result;

    SICNU_LOG_INFO( SicnuLogTags::Algorithms, QString( "PCA fusion: %1 bands, %2x%3" )
        .arg( nBands ).arg( width ).arg( height ) );

    const size_t n = static_cast<size_t>(width) * static_cast<size_t>(height);

    for ( int b = 0; b < nBands; ++b )
        if ( !msBands[b] )
            return result;

    // Step 1: mean and covariance over the SAME joint-valid sample — a
    // pixel participates only when every band is finite and not the
    // sentinel. Per-band means over each band's own valid set (the old
    // form) biased the centered products by Nj*(mu_joint-mu_perband)^2
    // whenever two bands had disjoint NoData, rotating PC1 away from the
    // streaming path (processNativeFusion "pca") which always uses the
    // joint set.
    QVector<double> means( nBands, 0.0 );
    uint64_t actualValidPixels = 0;
    for ( size_t i = 0; i < n; ++i )
    {
        bool valid = panBand[i] != nodata && std::isfinite( panBand[i] );
        for ( int b = 0; b < nBands && valid; ++b )
            valid = msBands[b][i] != nodata && std::isfinite( msBands[b][i] );
        if ( !valid )
            continue;
        actualValidPixels++;
        for ( int b = 0; b < nBands; ++b )
            means[b] += msBands[b][i];
    }
    if ( actualValidPixels <= 1 )
        return result;
    for ( int b = 0; b < nBands; ++b )
        means[b] /= static_cast<double>( actualValidPixels );

    // Covariance matrix (symmetric) over the identical joint-valid set.
    QVector<double> cov( nBands * nBands, 0.0 );
    for ( size_t i = 0; i < n; ++i )
    {
        bool valid = panBand[i] != nodata && std::isfinite( panBand[i] );
        for ( int b = 0; b < nBands && valid; ++b )
            valid = msBands[b][i] != nodata && std::isfinite( msBands[b][i] );
        if ( !valid )
            continue;

        for ( int b1 = 0; b1 < nBands; ++b1 )
        {
            for ( int b2 = b1; b2 < nBands; ++b2 )
            {
                double d1 = msBands[b1][i] - means[b1];
                double d2 = msBands[b2][i] - means[b2];
                cov[b1 * nBands + b2] += d1 * d2;
            }
        }
    }
    // Normalize by actual valid pixel count (sample covariance, N-1)
    for ( int i = 0; i < nBands * nBands; ++i )
        cov[i] /= static_cast<double>( actualValidPixels - 1 );
    // Fill symmetric
    for ( int b1 = 0; b1 < nBands; ++b1 )
        for ( int b2 = 0; b2 < b1; ++b2 )
            cov[b1 * nBands + b2] = cov[b2 * nBands + b1];

    // #670: the shared cyclic ImageEnhancement::jacobiEigen replaces the
    // inline classical Jacobi whose 100-total-rotation cap silently left the
    // covariance unconverged for >= ~10 bands. Layout preserved: eigVec
    // column j = eigenvector j; eigenvalues on the eigVal diagonal.
    QVector<double> eigVec( nBands * nBands, 0.0 );
    QVector<double> eigVal( nBands * nBands, 0.0 );
    {
        std::vector<std::vector<float>> A( nBands, std::vector<float>( nBands, 0.0f ) );
        for ( int i = 0; i < nBands; ++i )
            for ( int j = 0; j < nBands; ++j )
                A[static_cast<size_t>( i )][static_cast<size_t>( j )] =
                    static_cast<float>( cov[i * nBands + j] );
        std::vector<float> eigenvalues;
        std::vector<std::vector<float>> eigenvectors;
        ImageEnhancement::jacobiEigen( A, nBands, eigenvalues, eigenvectors );
        for ( int i = 0; i < nBands; ++i )
            for ( int j = 0; j < nBands; ++j )
                eigVec[i * nBands + j] =
                    eigenvectors[static_cast<size_t>( i )][static_cast<size_t>( j )];
        for ( int i = 0; i < nBands; ++i )
            eigVal[i * nBands + i] = eigenvalues[static_cast<size_t>( i )];
    }

    // Sort eigenvalues in descending order (PC1 = largest variance)
    QVector<int> eigIdx( nBands );
    for ( int i = 0; i < nBands; ++i ) eigIdx[i] = i;
    std::sort( eigIdx.begin(), eigIdx.end(), [&]( int a, int b ) {
        return eigVal[a * nBands + a] > eigVal[b * nBands + b];
    } );

    // Reorder eigenvectors by sorted eigenvalues
    QVector<double> sortedEigVec( nBands * nBands );
    for ( int i = 0; i < nBands; ++i )
        for ( int b = 0; b < nBands; ++b )
            sortedEigVec[b * nBands + i] = eigVec[b * nBands + eigIdx[i]];
    eigVec = sortedEigVec;

    // Sign convention (#611): Jacobi eigenvector signs are arbitrary. If the
    // leading eigenvector column is net-negative, substituting the pan band
    // (positively correlated with the scene) for PC1 would inject the pan
    // structure NEGATIVELY into every band - spatially inverted sharpening.
    // Force sum_b V[b,0] >= 0; projections and the inverse transform below
    // both use the same (negated) column, so the PCA round trip is unchanged.
    {
        double colSum = 0;
        for ( int b = 0; b < nBands; ++b )
            colSum += eigVec[b * nBands + 0];
        if ( colSum < 0 )
            for ( int b = 0; b < nBands; ++b )
                eigVec[b * nBands + 0] = -eigVec[b * nBands + 0];
    }

    // Step 3: Forward PCA (project data onto eigenvectors)
    QVector<QVector<float>> pc( nBands );
    for ( int b = 0; b < nBands; ++b )
        pc[b].resize( n );

    for ( size_t i = 0; i < n; ++i )
    {
        // Skip nodata pixels
        bool valid = panBand[i] != nodata && std::isfinite( panBand[i] );
        for ( int b = 0; b < nBands && valid; ++b )
            if ( msBands[b][i] == nodata || !std::isfinite( msBands[b][i] ) )
                { valid = false; break; }
        if ( !valid ) {
            for ( int pcIdx = 0; pcIdx < nBands; ++pcIdx )
                pc[pcIdx][i] = nodata;
            continue;
        }
        for ( int pcIdx = 0; pcIdx < nBands; ++pcIdx )
        {
            double val = 0;
            for ( int b = 0; b < nBands; ++b )
                val += ( msBands[b][i] - means[b] ) * eigVec[b * nBands + pcIdx];
            pc[pcIdx][i] = static_cast<float>( val );
        }
    }

    // Step 4: Replace PC1 with histogram-matched panchromatic
    QVector<float> panMatched( n );
    std::memcpy( panMatched.data(), panBand, n * sizeof( float ) );
    histogramMatch( panMatched.data(), n, pc[0].data(), n, nodata );

    // Step 5: Inverse PCA
    result.resize( nBands );
    for ( int b = 0; b < nBands; ++b )
        result[b].resize( n );

    // Use panMatched for PC1, original PCs for the rest
    for ( size_t i = 0; i < n; ++i )
    {
        // Skip nodata pixels
        if ( sicnu::rs::isNoDataValue( panMatched[i], nodata ) ) {
            for ( int b = 0; b < nBands; ++b )
                result[b][i] = nodata;
            continue;
        }
        bool valid = true;
        for ( int pcIdx = 1; pcIdx < nBands; ++pcIdx )
            if ( pc[pcIdx][i] == nodata || !std::isfinite( pc[pcIdx][i] ) )
                { valid = false; break; }
        if ( !valid ) {
            for ( int b = 0; b < nBands; ++b )
                result[b][i] = nodata;
            continue;
        }
        for ( int b = 0; b < nBands; ++b )
        {
            double val = 0;
            val += panMatched[i] * eigVec[b * nBands + 0]; // PC1 (replaced)
            for ( int pcIdx = 1; pcIdx < nBands; ++pcIdx )
                val += pc[pcIdx][i] * eigVec[b * nBands + pcIdx];
            result[b][i] = static_cast<float>( val + means[b] );
        }
    }

    return result;
}

// ---------------------------------------------------------------------------
// IHS fusion
// ---------------------------------------------------------------------------

QVector<QVector<float>> ImageFusion::ihsFusion(
    const float *msR, const float *msG, const float *msB,
    const float *panBand, int width, int height, float nodata )
{
    QVector<QVector<float>> result;
    if ( !msR || !msG || !msB || !panBand || width <= 0 || height <= 0 )
        return result;

    SICNU_LOG_INFO( SicnuLogTags::Algorithms, QString( "IHS fusion: %1x%2" ).arg( width ).arg( height ) );

    const size_t n = static_cast<size_t>(width) * static_cast<size_t>(height);

    // Step 1: Histogram-match pan to intensity (mean of R, G, B)
    // NaN participates in every gate below: since the #699/#675 convention
    // the calibrated/QUAC inputs carry NaN NoData, and NaN == nodata is
    // always false, so the sentinel compare alone lets NaN reach the IHS
    // math — whose NaN results the non-negative clamp then folds to 0.0f
    // (silent black pixels). Every sibling kernel checks finiteness explicitly;
    // parity here (kernels used directly by panels/tests).
    QVector<float> intensity( n );
    for ( size_t i = 0; i < n; ++i )
    {
        if ( msR[i] == nodata || msG[i] == nodata || msB[i] == nodata ||
             !std::isfinite( msR[i] ) || !std::isfinite( msG[i] ) || !std::isfinite( msB[i] ) )
            intensity[i] = nodata;
        else
            intensity[i] = ( msR[i] + msG[i] + msB[i] ) / 3.0f;
    }

    QVector<float> panMatched( n );
    std::memcpy( panMatched.data(), panBand, n * sizeof( float ) );
    histogramMatch( panMatched.data(), n, intensity.data(), n, nodata );

    // Step 2: RGB → IHS
    QVector<float> H( n ), S( n );
    for ( size_t i = 0; i < n; ++i )
    {
        if ( msR[i] == nodata || msG[i] == nodata || msB[i] == nodata ||
             !std::isfinite( msR[i] ) || !std::isfinite( msG[i] ) || !std::isfinite( msB[i] ) )
        {
            H[i] = nodata;
            S[i] = nodata;
            continue;
        }

        float r = msR[i], g = msG[i], b = msB[i];
        float ii, hh, ss;
        ImageEnhancement::rgbToIhs( r, g, b, ii, hh, ss );
        H[i] = hh;
        S[i] = ss;
    }

    // Step 3: Replace I with matched pan, IHS → RGB
    result.resize( 3 );
    for ( int b = 0; b < 3; ++b )
        result[b].resize( n );

    for ( size_t i = 0; i < n; ++i )
    {
        if ( H[i] == nodata || S[i] == nodata || !std::isfinite( H[i] ) ||
             !std::isfinite( S[i] ) ||
             sicnu::rs::isNoDataValue( panMatched[i], nodata ) )
        {
            result[0][i] = nodata;
            result[1][i] = nodata;
            result[2][i] = nodata;
            continue;
        }

        float newI = panMatched[i];
        float hue = H[i];
        float sat = S[i];
        float rOut = 0.0f, gOut = 0.0f, bOut = 0.0f;
        ImageEnhancement::ihsToRgb( newI, hue, sat, rOut, gOut, bOut );

        // Clamp to non-negative
        result[0][i] = std::max( 0.0f, rOut );
        result[1][i] = std::max( 0.0f, gOut );
        result[2][i] = std::max( 0.0f, bOut );
    }

    return result;
}

// ---------------------------------------------------------------------------
// Gram-Schmidt fusion (simulated-pan variant)
// ---------------------------------------------------------------------------

QVector<QVector<float>> ImageFusion::gramSchmidtFusion(
    const QVector<const float *> &msBands, int nBands,
    const float *panBand, int width, int height, float nodata )
{
    QVector<QVector<float>> result;
    if ( nBands <= 0 || !panBand || width <= 0 || height <= 0 )
        return result;
    if ( msBands.size() < nBands )
        return result;

    SICNU_LOG_INFO( SicnuLogTags::Algorithms, QString( "Gram-Schmidt fusion: %1 bands, %2x%3" )
        .arg( nBands ).arg( width ).arg( height ) );

    const size_t n = static_cast<size_t>(width) * static_cast<size_t>(height);

    // Validate band pointers.
    for ( int b = 0; b < nBands; ++b )
        if ( !msBands[b] )
            return result;

    // -----------------------------------------------------------------------
    // Step 1: simulated low-res pan = mean of MS bands (valid pixels only).
    // -----------------------------------------------------------------------
    QVector<float> synPan( n, 0.0f );
    for ( size_t i = 0; i < n; ++i )
    {
        bool valid = true;
        double sum = 0.0;
        for ( int b = 0; b < nBands; ++b )
        {
            if ( msBands[b][i] == nodata || !std::isfinite( msBands[b][i] ) )
            { valid = false; break; }
            sum += msBands[b][i];
        }
        synPan[i] = valid ? static_cast<float>( sum / nBands ) : nodata;
    }

    // -----------------------------------------------------------------------
    // Step 2: forward Gram-Schmidt orthogonalization on [synPan, MS_1..MS_n].
    //
    // Treat each band as a vector in pixel-space and orthonormalize with the
    // modified Gram-Schmidt process. GS_0 = synPan; each subsequent GS_k is the
    // residual of MS_k after removing its projection onto all prior GS_j.
    // The coefficient c_{k,j} = <MS_k, GS_j> / <GS_j, GS_j> is stored for the
    // inverse transform.
    // -----------------------------------------------------------------------
    const int total = nBands + 1;
    QVector<QVector<float>> gs( total );
    for ( int k = 0; k < total; ++k )
        gs[k].resize( n );

    // GS_0 <- synPan
    std::memcpy( gs[0].data(), synPan.data(), static_cast<size_t>( n ) * sizeof( float ) );

    // Coefficient matrix: coef[k][j] = <input_k, gs_j> / <gs_j, gs_j>
    QVector<QVector<double>> coef( total, QVector<double>( total, 0.0 ) );

    // Per-k validity mask, reused across the j-loop. A pixel contributes to
    // band k only if synPan (gs[0]) and MS band k are both valid; neither
    // changes during the j-loop, so the mask is computed once per k instead of
    // 2k+1 times inside the inner loops.
    std::vector<char> validMask( n, 0 );

    for ( int k = 1; k < total; ++k )
    {
        const int bandIdx = k - 1;
        // working <- ms[bandIdx]; build the validity mask in the same pass.
        QVector<float> work( n );
        for ( size_t i = 0; i < n; ++i )
        {
            const bool valid = ( gs[0][i] != nodata && std::isfinite( gs[0][i] ) &&
                                 msBands[bandIdx][i] != nodata && std::isfinite( msBands[bandIdx][i] ) );
            validMask[i] = valid ? 1 : 0;
            work[i] = valid ? msBands[bandIdx][i] : 0.0f;
        }

        for ( int j = 0; j < k; ++j )
        {
            // Coefficient c_{k,j} = Cov(work, GS_j) / Var(GS_j), computed over
            // the mean-centered vectors (standard Gram-Schmidt fusion). A
            // through-origin dot product is dominated by the bands' mean
            // offsets (DN imagery has large means), which leaves nearly all of
            // band k's offset in the residual and degrades spectral fidelity
            // after GS_0 is replaced by the high-res pan.
            double dot = 0.0;
            double normSq = 0.0;
            double sumWork = 0.0, sumG = 0.0;
            int64_t cnt = 0;
            for ( size_t i = 0; i < n; ++i )
            {
                if ( !validMask[i] )
                    continue;
                dot += static_cast<double>( work[i] ) * gs[j][i];
                normSq += static_cast<double>( gs[j][i] ) * gs[j][i];
                sumWork += static_cast<double>( work[i] );
                sumG += static_cast<double>( gs[j][i] );
                ++cnt;
            }
            double c = 0.0;
            if ( cnt > 1 )
            {
                const double invN = 1.0 / static_cast<double>( cnt );
                const double workMean = sumWork * invN;
                const double gMean = sumG * invN;
                double cDot = 0.0, cNorm = 0.0;
                for ( size_t i = 0; i < n; ++i )
                {
                    if ( !validMask[i] )
                        continue;
                    const double wc = static_cast<double>( work[i] ) - workMean;
                    const double gc = static_cast<double>( gs[j][i] ) - gMean;
                    cDot += wc * gc;
                    cNorm += gc * gc;
                }
                c = ( cNorm > 1e-20 ) ? ( cDot / cNorm ) : 0.0;
            }
            coef[k][j] = c;
            for ( size_t i = 0; i < n; ++i )
            {
                if ( !validMask[i] )
                    continue;
                work[i] = static_cast<float>( work[i] - c * gs[j][i] );
            }
        }

        // gs[k] <- work (with nodata preserved)
        for ( size_t i = 0; i < n; ++i )
            gs[k][i] = validMask[i] ? work[i] : nodata;
    }

    // -----------------------------------------------------------------------
    // Step 3: histogram-match the high-res pan to GS_0 and substitute as GS_0'.
    // -----------------------------------------------------------------------
    QVector<float> panMatched( n );
    std::memcpy( panMatched.data(), panBand, static_cast<size_t>( n ) * sizeof( float ) );
    histogramMatch( panMatched.data(), n, gs[0].data(), n, nodata );

    // -----------------------------------------------------------------------
    // Step 4: inverse Gram-Schmidt.
    //   MS_k = GS_k + sum_{j<k} coef[k][j] * GS_j,  with GS_0 replaced by pan'.
    // -----------------------------------------------------------------------
    result.resize( nBands );
    for ( int b = 0; b < nBands; ++b )
        result[b].resize( n );

    for ( size_t i = 0; i < n; ++i )
    {
        // A pixel is only reconstructable if synPan and all MS bands were valid
        // (gs components carry nodata otherwise) and pan is valid.
        bool valid = ( !sicnu::rs::isNoDataValue( panMatched[i], nodata ) );
        if ( valid )
        {
            for ( int k = 0; k <= nBands; ++k )
            {
                if ( gs[k][i] == nodata || !std::isfinite( gs[k][i] ) )
                { valid = false; break; }
            }
        }
        if ( !valid )
        {
            for ( int b = 0; b < nBands; ++b )
                result[b][i] = nodata;
            continue;
        }

        // gs0Sub = panMatched
        double gs0Sub = panMatched[i];
        for ( int b = 0; b < nBands; ++b )
        {
            const int k = b + 1;
            // MS_k = GS_k + sum_{j=0..k-1} coef[k][j] * GS'_j ; GS'_0 = panMatched
            double val = gs[k][i] + coef[k][0] * gs0Sub;
            for ( int j = 1; j < k; ++j )
                val += coef[k][j] * gs[j][i];
            result[b][i] = static_cast<float>( val );
        }
    }

    return result;
}

namespace {

// Helper: accumulate statistics using Welford's algorithm for numerical stability
struct StatsAccumulator {
    int64_t count = 0;
    double mean_ = 0.0;
    double m2 = 0.0;

    void add(double val) {
        count++;
        double delta = val - mean_;
        mean_ += delta / count;
        m2 += delta * (val - mean_);
    }

    double mean() const {
        return mean_;
    }

    double stddev() const {
        if (count <= 1) return 0.0;
        double var = m2 / (count - 1);
        return (var > 0.0) ? std::sqrt(var) : 0.0;
    }
};

/// Map a north-up, rotation-free pan pixel window to the covering integer
/// window on the MS pixel lattice. Pixel size alone is not enough: a shifted
/// MS origin otherwise misregisters every fused pixel even when both rasters
/// overlap.
void panWindowToMsPixels( const std::array<double, 6> &panGt,
                          const std::array<double, 6> &msGt,
                          int xOff, int yOff, int tw, int th,
                          int &msXOff, int &msYOff, int &msW, int &msH )
{
    const double panGeoX0 = panGt[0] + static_cast<double>( xOff ) * panGt[1];
    const double panGeoX1 = panGt[0] + static_cast<double>( xOff + tw ) * panGt[1];
    const double panGeoY0 = panGt[3] + static_cast<double>( yOff ) * panGt[5];
    const double panGeoY1 = panGt[3] + static_cast<double>( yOff + th ) * panGt[5];
    const double msX0 = ( panGeoX0 - msGt[0] ) / msGt[1];
    const double msX1 = ( panGeoX1 - msGt[0] ) / msGt[1];
    const double msY0 = ( panGeoY0 - msGt[3] ) / msGt[5];
    const double msY1 = ( panGeoY1 - msGt[3] ) / msGt[5];
    const double minX = std::min( msX0, msX1 );
    const double maxX = std::max( msX0, msX1 );
    const double minY = std::min( msY0, msY1 );
    const double maxY = std::max( msY0, msY1 );
    const double epsX = 1e-9 * std::max( { 1.0, std::abs( minX ), std::abs( maxX ) } );
    const double epsY = 1e-9 * std::max( { 1.0, std::abs( minY ), std::abs( maxY ) } );
    msXOff = static_cast<int>( std::floor( minX + epsX ) );
    msYOff = static_cast<int>( std::floor( minY + epsY ) );
    msW = std::max( 1, static_cast<int>( std::ceil( maxX - epsX ) ) - msXOff );
    msH = std::max( 1, static_cast<int>( std::ceil( maxY - epsY ) ) - msYOff );
}

} // anonymous namespace

bool ImageFusion::processNativeFusionImpl( const QString &panPath, const QString &msPath,
                                           const QString &targetPath,
                                           const NativeFusionParams &params,
                                           QString *errorMessage )
{
    // Publish through staging: the writer below targets a staged path beside
    // the target, published atomically only on success — a failed run can
    // neither leave a partial product at the target nor destroy the previous
    // result there (GUI/CLI direct paths bypass the OutputCommitter) (#617).
    auto staged = sicnu::processing::makeStagedRasterOutput( targetPath, errorMessage );
    if ( !staged )
        return false;
    const QString &outputPath = staged->stagedPath();

    GdalDatasetWrapper panDataset;
    if ( !panDataset.open( panPath ) )
    {
        if ( errorMessage )
            *errorMessage = panDataset.lastError();
        return false;
    }

    GdalDatasetWrapper msDataset;
    if ( !msDataset.open( msPath ) )
    {
        if ( errorMessage )
            *errorMessage = msDataset.lastError();
        return false;
    }

    // Grid preflight checks
    const sicnu::data::GridCompatReport gridReport =
        sicnu::data::compareGrids( sicnu::processing::gridFromDataset( panDataset ),
                                   sicnu::processing::gridFromDataset( msDataset ) );
    for ( const sicnu::data::GridCompatIssue &issue : gridReport.issues )
    {
        if ( issue.verdict == sicnu::data::GridCompatVerdict::PixelSizeMismatch )
        {
            continue;
        }
        if ( issue.blocking )
        {
            if ( errorMessage )
                *errorMessage = QStringLiteral( "Pan and multispectral rasters are not co-registered: %1" )
                                    .arg( issue.message );
            return false;
        }
    }

    // A03-6 (track finding; commit messages alias it "A14" — not the A14
    // performance work package): exactly one side georeferenced is not
    // co-registered.
    // compareGrids returns no issues when EITHER side lacks a geotransform
    // — its documented fallback covers BOTH-unreferenced synthetic rasters.
    // The resample ratio below, however, is derived from the geotransforms:
    // a GT-less raster reports GDAL's default identity transform, so an
    // asymmetric pair silently routes through the same-resolution clamp
    // path (readBandWindow clamps the pan-grid window to the smaller MS
    // raster and pads the remainder with the declared sentinel) and voids
    // most of the output with no error (the diag4 evidence). Refuse it.
    if ( panDataset.hasGeoTransform() != msDataset.hasGeoTransform() )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "Pan and multispectral rasters are not co-registered: %1" )
                                .arg( panDataset.hasGeoTransform()
                                          ? QStringLiteral( "the multispectral raster has no geotransform" )
                                          : QStringLiteral( "the panchromatic raster has no geotransform" ) );
        return false;
    }

    const int w = panDataset.width();
    const int h = panDataset.height();
    const int msBands = msDataset.bandCount();
    if ( msBands < 1 )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "Multispectral raster has no bands" );
        return false;
    }

    const int nMsBands = msBands;
    int nOutBands = nMsBands;
    if ( params.method == QStringLiteral( "ihs" ) )
    {
        nOutBands = 3;
        if ( params.redIdx < 0 || params.greenIdx < 0 || params.blueIdx < 0 ||
             params.redIdx >= nMsBands || params.greenIdx >= nMsBands || params.blueIdx >= nMsBands )
        {
            if ( errorMessage )
                *errorMessage = QStringLiteral(
                    "Invalid RGB band selection for IHS fusion: redIdx/greenIdx/blueIdx are "
                    "0-BASED indices into the MS raster (0..%1)" )
                        .arg( nMsBands - 1 );
            return false;
        }
        if ( params.redIdx == params.greenIdx || params.redIdx == params.blueIdx
             || params.greenIdx == params.blueIdx )
        {
            if ( errorMessage )
                *errorMessage = QStringLiteral(
                    "IHS fusion requires three DISTINCT 0-based RGB band indices "
                    "(got red=%1 green=%2 blue=%3)" )
                        .arg( params.redIdx )
                        .arg( params.greenIdx )
                        .arg( params.blueIdx );
            return false;
        }
    }

    // Create GeoTIFF output dataset for streaming writes
    GdalDatasetWrapper outDataset;
    if ( !outDataset.create( outputPath, w, h, nOutBands, GDT_Float32,
                             panDataset.geoTransform(), panDataset.projection(), errorMessage ) )
    {
        return false;
    }
    // A failure after the output file exists must not leave a truncated
    // GeoTIFF behind as a seemingly valid raster (GUI/CLI direct paths
    // bypass the OutputCommitter) (#617).
    struct OutputCleanupGuard
    {
        QString path;
        bool keep = false;
        ~OutputCleanupGuard()
        {
            if ( !keep )
                QFile::remove( path );
        }
    } outputGuard{ outputPath, false };

    // Per-band declared sentinels (R14-A): each input band's own declaration
    // is washed to NaN at its read boundary (readPanWindow / readMsWindow
    // below), so heterogeneous declarations across pan and MS bands are all
    // honored — the previous single working sentinel (pan's, else the first
    // declaring MS band) let every other band's voids pass as data (#445's
    // per-band closure). The working sentinel the kernels see is NaN, which
    // every kernel already guards via !std::isfinite (the IHS path documented
    // that NaN inputs occur in production); void outputs are NaN with NaN
    // tags, matching the spectral-family wash convention.
    float panSentinel = std::numeric_limits<float>::quiet_NaN();
    {
        bool has = false;
        const double nd = panDataset.bandNoDataValue( 1, &has );
        if ( has && std::isfinite( nd ) )
            panSentinel = static_cast<float>( nd );
    }
    std::vector<float> msSentinels( static_cast<size_t>( msBands ),
                                    std::numeric_limits<float>::quiet_NaN() );
    for ( int b = 1; b <= msBands; ++b )
    {
        bool has = false;
        const double nd = msDataset.bandNoDataValue( b, &has );
        if ( has && std::isfinite( nd ) )
            msSentinels[static_cast<size_t>( b - 1 )] = static_cast<float>( nd );
    }
    const float nodata = std::numeric_limits<float>::quiet_NaN();
    for ( int b = 0; b < nOutBands; ++b )
        outDataset.setBandNoDataValue( b + 1, std::numeric_limits<double>::quiet_NaN() );

    const int tileW = std::max( 16, params.tileWidth <= 0 ? 512 : params.tileWidth );
    const int tileH = std::max( 16, params.tileHeight <= 0 ? 512 : params.tileHeight );

    const int cols = ( w + tileW - 1 ) / tileW;
    const int rows = ( h + tileH - 1 ) / tileH;
    const size_t maxTilePixels = static_cast<size_t>( tileW ) * tileH;

    // Buffer allocations (reused across all tiles)
    std::vector<float> panBuf( maxTilePixels );
    std::vector<std::vector<float>> msBuf( nMsBands, std::vector<float>( maxTilePixels ) );
    std::vector<std::vector<float>> outBuf( nOutBands, std::vector<float>( maxTilePixels ) );

    // Heterogeneous-resolution support: compareGrids allows PixelSizeMismatch
    // (non-blocking), so the MS raster may have a different pixel size than the
    // pan. The tile loops iterate the pan grid; each MS window is therefore
    // mapped to the MS pixel grid and GDAL resamples on read. When the pixel
    // sizes match, this is an identity mapping (native read).
    const auto panGt = panDataset.geoTransform();
    const auto msGt = msDataset.geoTransform();
    const double panResX = std::abs( panGt[1] );
    const double panResY = std::abs( panGt[5] );
    const double msResX = std::abs( msGt[1] );
    const double msResY = std::abs( msGt[5] );
    const double scaleX = ( msResX > 1e-12 ) ? ( panResX / msResX ) : 1.0;
    const double scaleY = ( msResY > 1e-12 ) ? ( panResY / msResY ) : 1.0;
    const bool resampleMs = ( std::abs( scaleX - 1.0 ) > 1e-9 || std::abs( scaleY - 1.0 ) > 1e-9 );
    if ( resampleMs )
    {
        // QString::arg has no printf verbs — %.6g would print literally and
        // warn ("Argument missing"). Format the numbers explicitly.
        SICNU_LOG_INFO( SicnuLogTags::Algorithms,
                        QString( "Fusion: pan %1 x %2 vs MS %3 x %4 — MS tiles "
                                 "will be resampled to the pan grid" )
                            .arg( panResX, 0, 'g', 6 )
                            .arg( panResY, 0, 'g', 6 )
                            .arg( msResX, 0, 'g', 6 )
                            .arg( msResY, 0, 'g', 6 ) );
    }

    // readMsWindow: read MS @band (1-based) for the pan-grid tile at (xOff,
    // yOff, tw, th) into a tw*th buffer. When resolutions differ, the pan
    // tile's geospatial footprint is mapped onto the MS pixel lattice and
    // GDAL resamples; origins need not coincide.
    auto readMsWindow = [&]( int band, int xOff, int yOff, int tw, int th,
                             float *buf ) -> bool {
        bool ok = false;
        if ( !resampleMs )
        {
            ok = msDataset.readBandWindow( band, xOff, yOff, tw, th, buf );
        }
        else
        {
            int msXOff = 0, msYOff = 0, msW = 0, msH = 0;
            panWindowToMsPixels( panGt, msGt, xOff, yOff, tw, th,
                                 msXOff, msYOff, msW, msH );
            ok = msDataset.readBandWindowScaled( band, msXOff, msYOff, msW, msH,
                                                 buf, tw, th, nodata );
        }
        if ( ok )
        {
            // Wash this band's own declared sentinel to NaN (R14-A per-band
            // NoData). Exact matches only: values GDAL resampling already
            // blended across a sentinel edge stay finite — a pre-existing
            // limitation of resample-then-mask, not altered here.
            // ±Inf is washed too (R18-A): the operator family treats any
            // non-finite sample as void (band_math, atmospheric streaming);
            // an Inf pixel must never enter a fused product as ±Inf data.
            const float sentinel = msSentinels[static_cast<size_t>( band - 1 )];
            const size_t n = static_cast<size_t>( tw ) * th;
            if ( std::isfinite( sentinel ) )
            {
                for ( size_t i = 0; i < n; ++i )
                    if ( buf[i] == sentinel || !std::isfinite( buf[i] ) )
                        buf[i] = std::numeric_limits<float>::quiet_NaN();
            }
            else
            {
                for ( size_t i = 0; i < n; ++i )
                    if ( !std::isfinite( buf[i] ) )
                        buf[i] = std::numeric_limits<float>::quiet_NaN();
            }
        }
        return ok;
    };

    // Pan reads go through one washed boundary too: pan band 1's declared
    // sentinel becomes NaN before any method consumes the buffer (R14-A);
    // ±Inf is void here for the same R18-A reason as the MS wash above.
    auto readPanWindow = [&]( int xOff, int yOff, int tw, int th, float *buf ) -> bool {
        if ( !panDataset.readBandWindow( 1, xOff, yOff, tw, th, buf ) )
            return false;
        {
            const size_t n = static_cast<size_t>( tw ) * th;
            for ( size_t i = 0; i < n; ++i )
                if ( !std::isfinite( buf[i] ) )
                    buf[i] = std::numeric_limits<float>::quiet_NaN();
                else if ( std::isfinite( panSentinel ) && buf[i] == panSentinel )
                    buf[i] = std::numeric_limits<float>::quiet_NaN();
        }
        return true;
    };

    if ( params.method == QStringLiteral( "linear" ) )
    {
        // swarm-review PROC-A1-5: count the pixels that are valid in the pan
        // band AND every MS band. An all-NoData scene must fail with a typed
        // refusal (the PCA branch already does) instead of "succeeding" with
        // an all-void product.
        int64_t linearValidPixels = 0;
        // Clamp panWeight to [0,1] exactly like the in-memory kernel
        // (linearWeighted): the ms weights are clamped below and the
        // equal-weight default (1 - panWeight) assumes the same domain; an
        // out-of-range value used to weight the pan unclamped on this
        // streaming route (R18-A, review R1 P2).
        const float panW = std::clamp( params.panWeight, 0.0f, 1.0f );
        QVector<float> weights = params.msWeights;
        if ( weights.isEmpty() )
        {
            weights.resize( nMsBands );
            float defaultMsWeight = 1.0f - panW;
            for ( int b = 0; b < nMsBands; ++b )
                weights[b] = defaultMsWeight;
        }
        else if ( weights.size() < nMsBands )
        {
            // A non-empty weight list shorter than the band count would read
            // weights[b] out of bounds below (#677). Pad with the same
            // equal-weight default the empty case uses and report it.
            const float defaultMsWeight = 1.0f - panW;
            QString paddedBands;
            for ( int b = weights.size(); b < nMsBands; ++b )
            {
                weights.append( defaultMsWeight );
                if ( !paddedBands.isEmpty() )
                    paddedBands += QStringLiteral( ", " );
                paddedBands += QString::number( b + 1 );
            }
            SICNU_LOG_WARN( SicnuLogTags::Algorithms,
                QString( "Linear fusion: %1 msWeights given for %2 MS bands — "
                         "padded band(s) %3 with default weight %4" )
                    .arg( params.msWeights.size() ).arg( nMsBands )
                    .arg( paddedBands ).arg( defaultMsWeight ) );
        }

        for ( int r = 0; r < rows; ++r )
        {
            const int yOff = r * tileH;
            const int th = std::min( tileH, h - yOff );
            for ( int c = 0; c < cols; ++c )
            {
                const int xOff = c * tileW;
                const int tw = std::min( tileW, w - xOff );
                const size_t tileSize = static_cast<size_t>( tw ) * th;

                if ( !readPanWindow( xOff, yOff, tw, th, panBuf.data() ) )
                    return false;
                for ( int b = 0; b < nMsBands; ++b )
                {
                    if ( !readMsWindow( b + 1, xOff, yOff, tw, th, msBuf[b].data() ) )
                        return false;
                }

                for ( size_t i = 0; i < tileSize; ++i )
                {
                    // #1754 residual (R29-T01): the pre-count used isnan, so
                    // an Inf panchromatic/ms pixel counted as VALID here
                    // while the kernel below correctly writes nodata — the
                    // "all-invalid tile" refusal could then be skipped on an
                    // all-Inf input. isfinite matches the kernel's verdict.
                    if ( sicnu::rs::isNoDataValue( panBuf[i], nodata ) )
                        continue;
                    bool validMs = true;
                    for ( int b = 0; b < nMsBands; ++b )
                    {
                        if ( msBuf[b][i] == nodata || !std::isfinite( msBuf[b][i] ) )
                        {
                            validMs = false;
                            break;
                        }
                    }
                    if ( validMs )
                        ++linearValidPixels;
                }

                for ( int b = 0; b < nMsBands; ++b )
                {
                    const float msW = std::clamp( weights[b], 0.0f, 1.0f );
                    const float *msData = msBuf[b].data();
                    float *outData = outBuf[b].data();

                    for ( size_t i = 0; i < tileSize; ++i )
                    {
                        if ( msData[i] == nodata || panBuf[i] == nodata ||
                             !std::isfinite( msData[i] ) || !std::isfinite( panBuf[i] ) )
                        {
                            outData[i] = nodata;
                        }
                        else
                        {
                            outData[i] = msW * msData[i] + panW * panBuf[i];
                        }
                    }
                    if ( !outDataset.writeBandWindow( b + 1, xOff, yOff, tw, th, outData ) )
                        return false;
                }
            }
        }
        if ( linearValidPixels == 0 )
        {
            // A refusal without a reason is indistinguishable from a silent
            // failure (Oracle-D: recognizable states). The all-NoData scene is
            // bad input for a weighting method — same typed refusal the PCA
            // branch below issues (swarm-review PROC-A1-5).
            if ( errorMessage )
                *errorMessage = QStringLiteral(
                    "Linear fusion found no pixel valid in both the pan and MS rasters "
                    "(NoData/NaN/Inf everywhere) — nothing to weight" );
            return false;
        }
        // GDALClose is where the GTiff driver reports deferred write
        // failures: the output only counts as kept when the close flushed
        // clean (the guard removes the partial file otherwise) (#617).
        QString closeError;
        if ( !outDataset.closeWithError( &closeError ) )
        {
            if ( errorMessage )
                *errorMessage = closeError.isEmpty()
                                    ? QStringLiteral( "Failed to flush fused output" )
                                    : closeError;
            return false;
        }
        QString publishError;
        if ( !staged->publish( &publishError ) )
        {
            if ( errorMessage )
                *errorMessage = publishError.isEmpty()
                                    ? QStringLiteral( "Failed to publish fused output" )
                                    : publishError;
            return false;
        }
        outputGuard.keep = true;
    return true;
    }
    else if ( params.method == QStringLiteral( "brovey" ) )
    {
        std::vector<float> msSum( maxTilePixels );
        // A pixel is only fusable when EVERY MS band (and the pan band) is
        // valid — mirrors the in-memory brovey() kernel so streaming output
        // cannot invent values from a partial band sum (#700).
        std::vector<bool> validPixel( maxTilePixels );
        // swarm-review PROC-A1-5: all-NoData scenes must refuse, not produce
        // an all-void "successful" product (same typed refusal as PCA).
        int64_t broveyValidPixels = 0;

        for ( int r = 0; r < rows; ++r )
        {
            const int yOff = r * tileH;
            const int th = std::min( tileH, h - yOff );
            for ( int c = 0; c < cols; ++c )
            {
                const int xOff = c * tileW;
                const int tw = std::min( tileW, w - xOff );
                const size_t tileSize = static_cast<size_t>( tw ) * th;

                if ( !readPanWindow( xOff, yOff, tw, th, panBuf.data() ) )
                    return false;
                std::fill_n( msSum.begin(), tileSize, 0.0f );
                std::fill_n( validPixel.begin(), tileSize, true );

                for ( int b = 0; b < nMsBands; ++b )
                {
                    if ( !readMsWindow( b + 1, xOff, yOff, tw, th, msBuf[b].data() ) )
                        return false;
                    const float *msData = msBuf[b].data();
                    for ( size_t i = 0; i < tileSize; ++i )
                    {
                        if ( !validPixel[i] )
                            continue;
                        if ( sicnu::rs::isNoDataValue( msData[i], nodata ) )
                            validPixel[i] = false;
                        else
                            msSum[i] += msData[i];
                    }
                }

                for ( int b = 0; b < nMsBands; ++b )
                {
                    const float *msData = msBuf[b].data();
                    float *outData = outBuf[b].data();

                    for ( size_t i = 0; i < tileSize; ++i )
                    {
                        if ( !validPixel[i] ||
                             sicnu::rs::isNoDataValue( panBuf[i], nodata ) ||
                             msSum[i] <= 1e-10f )  // negative band sums invert signs -> NoData
                        {
                            outData[i] = nodata;
                        }
                        else
                        {
                            outData[i] = ( msData[i] / msSum[i] ) * panBuf[i];
                            if ( b == 0 )
                                ++broveyValidPixels;
                        }
                    }
                    if ( !outDataset.writeBandWindow( b + 1, xOff, yOff, tw, th, outData ) )
                        return false;
                }
            }
        }
        if ( broveyValidPixels == 0 )
        {
            if ( errorMessage )
                *errorMessage = QStringLiteral(
                    "Brovey fusion found no pixel valid in both the pan and MS rasters "
                    "(NoData/NaN everywhere) — nothing to redistribute" );
            return false;
        }
        // Stamp Brovey output as NonRadiometricVisual so downstream quantitative
        // operators (spectral indices, band math, calibration) fail closed in preflight.
        if ( void *hOut = outDataset.dataset() )
        {
            const QByteArray token = exp_radiometric::vocabulary::canonicalToken(
                                         exp_radiometric::RadiometricUnit::NonRadiometricVisual )
                                         .toUtf8();
            GDALSetMetadataItem( static_cast<GDALDatasetH>( hOut ),
                                 "SICNU_RADIOMETRIC_STATE",
                                 token.constData(),
                                 nullptr );
        }
        // GDALClose is where the GTiff driver reports deferred write
        // failures: the output only counts as kept when the close flushed
        // clean (the guard removes the partial file otherwise) (#617).
        QString closeError;
        if ( !outDataset.closeWithError( &closeError ) )
        {
            if ( errorMessage )
                *errorMessage = closeError.isEmpty()
                                    ? QStringLiteral( "Failed to flush fused output" )
                                    : closeError;
            return false;
        }
        QString publishError;
        if ( !staged->publish( &publishError ) )
        {
            if ( errorMessage )
                *errorMessage = publishError.isEmpty()
                                    ? QStringLiteral( "Failed to publish fused output" )
                                    : publishError;
            return false;
        }
        outputGuard.keep = true;
    return true;
    }
    else if ( params.method == QStringLiteral( "ihs" ) )
    {
        // PASS 1: Accumulate global statistics for Intensity and Pan
        StatsAccumulator statsI, statsP;
        for ( int r = 0; r < rows; ++r )
        {
            const int yOff = r * tileH;
            const int th = std::min( tileH, h - yOff );
            for ( int c = 0; c < cols; ++c )
            {
                const int xOff = c * tileW;
                const int tw = std::min( tileW, w - xOff );
                const size_t tileSize = static_cast<size_t>( tw ) * th;

                if ( !readPanWindow( xOff, yOff, tw, th, panBuf.data() ) ||
                     !readMsWindow( params.redIdx + 1, xOff, yOff, tw, th, msBuf[0].data() ) ||
                     !readMsWindow( params.greenIdx + 1, xOff, yOff, tw, th, msBuf[1].data() ) ||
                     !readMsWindow( params.blueIdx + 1, xOff, yOff, tw, th, msBuf[2].data() ) )
                    return false;

                const float *msR = msBuf[0].data();
                const float *msG = msBuf[1].data();
                const float *msB = msBuf[2].data();

                for ( size_t i = 0; i < tileSize; ++i )
                {
                    if ( msR[i] != nodata && msG[i] != nodata && msB[i] != nodata &&
                         panBuf[i] != nodata && std::isfinite( msR[i] ) &&
                         std::isfinite( msG[i] ) && std::isfinite( msB[i] ) && std::isfinite( panBuf[i] ) )
                    {
                        float intensity = ( msR[i] + msG[i] + msB[i] ) / 3.0f;
                        statsI.add( intensity );
                        statsP.add( panBuf[i] );
                    }
                }
            }
        }

        // swarm-review PROC-A1-5: an all-NoData scene has no intensity/pan
        // statistics to match — refuse with a reason instead of publishing an
        // all-void product as a success (the PCA branch already refuses).
        if ( statsI.count == 0 )
        {
            if ( errorMessage )
                *errorMessage = QStringLiteral(
                    "IHS fusion found no pixel valid in both the pan and MS rasters "
                    "(NoData/NaN everywhere) — cannot match intensity statistics" );
            return false;
        }

        double stdI = statsI.stddev();
        double stdP = statsP.stddev();
        double scale = ( stdP > 1e-10 ) ? ( stdI / stdP ) : 1.0;
        double meanI = statsI.mean();
        double meanP = statsP.mean();

        // PASS 2: Stream transform and write
        for ( int r = 0; r < rows; ++r )
        {
            const int yOff = r * tileH;
            const int th = std::min( tileH, h - yOff );
            for ( int c = 0; c < cols; ++c )
            {
                const int xOff = c * tileW;
                const int tw = std::min( tileW, w - xOff );
                const size_t tileSize = static_cast<size_t>( tw ) * th;

                if ( !readPanWindow( xOff, yOff, tw, th, panBuf.data() ) ||
                     !readMsWindow( params.redIdx + 1, xOff, yOff, tw, th, msBuf[0].data() ) ||
                     !readMsWindow( params.greenIdx + 1, xOff, yOff, tw, th, msBuf[1].data() ) ||
                     !readMsWindow( params.blueIdx + 1, xOff, yOff, tw, th, msBuf[2].data() ) )
                    return false;

                const float *msR = msBuf[0].data();
                const float *msG = msBuf[1].data();
                const float *msB = msBuf[2].data();

                for ( size_t i = 0; i < tileSize; ++i )
                {
                    if ( msR[i] == nodata || msG[i] == nodata || msB[i] == nodata ||
                         panBuf[i] == nodata || !std::isfinite( msR[i] ) ||
                         !std::isfinite( msG[i] ) || !std::isfinite( msB[i] ) || !std::isfinite( panBuf[i] ) )
                    {
                        outBuf[0][i] = nodata;
                        outBuf[1][i] = nodata;
                        outBuf[2][i] = nodata;
                        continue;
                    }

                    float panMatched = static_cast<float>( ( panBuf[i] - meanP ) * scale + meanI );
                    float red = msR[i], green = msG[i], blue = msB[i];
                    float oldI, hue, sat;
                    ImageEnhancement::rgbToIhs( red, green, blue, oldI, hue, sat );

                    float newI = panMatched;
                    float rOut = 0.0f, gOut = 0.0f, bOut = 0.0f;
                    ImageEnhancement::ihsToRgb( newI, hue, sat, rOut, gOut, bOut );

                    outBuf[0][i] = std::max( 0.0f, rOut );
                    outBuf[1][i] = std::max( 0.0f, gOut );
                    outBuf[2][i] = std::max( 0.0f, bOut );
                }

                for ( int b = 0; b < 3; ++b )
                {
                    if ( !outDataset.writeBandWindow( b + 1, xOff, yOff, tw, th, outBuf[b].data() ) )
                        return false;
                }
            }
        }
        // GDALClose is where the GTiff driver reports deferred write
        // failures: the output only counts as kept when the close flushed
        // clean (the guard removes the partial file otherwise) (#617).
        QString closeError;
        if ( !outDataset.closeWithError( &closeError ) )
        {
            if ( errorMessage )
                *errorMessage = closeError.isEmpty()
                                    ? QStringLiteral( "Failed to flush fused output" )
                                    : closeError;
            return false;
        }
        QString publishError;
        if ( !staged->publish( &publishError ) )
        {
            if ( errorMessage )
                *errorMessage = publishError.isEmpty()
                                    ? QStringLiteral( "Failed to publish fused output" )
                                    : publishError;
            return false;
        }
        outputGuard.keep = true;
    return true;
    }
    else if ( params.method == QStringLiteral( "pca" ) )
    {
        // 2-PASS TILE STREAMING FOR PCA FUSION
        // PASS 1: Accumulate online mean and covariance matrix for MS bands
        std::vector<double> msMean( nMsBands, 0.0 );
        StatsAccumulator statsP;
        int64_t validPixels = 0;

        for ( int r = 0; r < rows; ++r )
        {
            const int yOff = r * tileH;
            const int th = std::min( tileH, h - yOff );
            for ( int c = 0; c < cols; ++c )
            {
                const int xOff = c * tileW;
                const int tw = std::min( tileW, w - xOff );
                const size_t tileSize = static_cast<size_t>( tw ) * th;

                if ( !readPanWindow( xOff, yOff, tw, th, panBuf.data() ) )
                    return false;
                for ( int b = 0; b < nMsBands; ++b )
                {
                    if ( !readMsWindow( b + 1, xOff, yOff, tw, th, msBuf[b].data() ) )
                        return false;
                }

                for ( size_t i = 0; i < tileSize; ++i )
                {
                    if ( sicnu::rs::isNoDataValue( panBuf[i], nodata ) )
                        continue;

                    bool validMs = true;
                    for ( int b = 0; b < nMsBands; ++b )
                    {
                        if ( msBuf[b][i] == nodata || !std::isfinite( msBuf[b][i] ) )
                        {
                            validMs = false;
                            break;
                        }
                    }
                    if ( !validMs )
                        continue;

                    statsP.add( panBuf[i] );
                    for ( int b = 0; b < nMsBands; ++b )
                        msMean[b] += msBuf[b][i];
                    validPixels++;
                }
            }
        }

        if ( validPixels == 0 )
        {
            // A refusal without a reason is indistinguishable from a silent
            // failure (Oracle-D: recognizable states). The all-NoData scene
            // is bad input for a statistics-driven method.
            if ( errorMessage )
                *errorMessage = QStringLiteral(
                    "PCA fusion found no pixel valid in both the pan and MS rasters "
                    "(NoData/NaN everywhere) — cannot estimate covariance" );
            return false;
        }

        for ( int b = 0; b < nMsBands; ++b )
            msMean[b] /= static_cast<double>( validPixels );

        // Covariance matrix computation
        std::vector<std::vector<double>> cov( nMsBands, std::vector<double>( nMsBands, 0.0 ) );
        for ( int r = 0; r < rows; ++r )
        {
            const int yOff = r * tileH;
            const int th = std::min( tileH, h - yOff );
            for ( int c = 0; c < cols; ++c )
            {
                const int xOff = c * tileW;
                const int tw = std::min( tileW, w - xOff );
                const size_t tileSize = static_cast<size_t>( tw ) * th;

                if ( !readPanWindow( xOff, yOff, tw, th, panBuf.data() ) )
                    return false;
                for ( int b = 0; b < nMsBands; ++b )
                {
                    if ( !readMsWindow( b + 1, xOff, yOff, tw, th, msBuf[b].data() ) )
                        return false;
                }

                for ( size_t i = 0; i < tileSize; ++i )
                {
                    if ( sicnu::rs::isNoDataValue( panBuf[i], nodata ) )
                        continue;

                    bool validMs = true;
                    for ( int b = 0; b < nMsBands; ++b )
                    {
                        if ( msBuf[b][i] == nodata || !std::isfinite( msBuf[b][i] ) )
                        {
                            validMs = false;
                            break;
                        }
                    }
                    if ( !validMs )
                        continue;

                    for ( int b1 = 0; b1 < nMsBands; ++b1 )
                    {
                        double d1 = msBuf[b1][i] - msMean[b1];
                        for ( int b2 = 0; b2 < nMsBands; ++b2 )
                        {
                            double d2 = msBuf[b2][i] - msMean[b2];
                            cov[b1][b2] += d1 * d2;
                        }
                    }
                }
            }
        }

        const double covDivisor = static_cast<double>( validPixels > 1 ? validPixels - 1 : 1 );
        for ( int b1 = 0; b1 < nMsBands; ++b1 )
            for ( int b2 = 0; b2 < nMsBands; ++b2 )
                cov[b1][b2] /= covDivisor;

        // #670: delegate to the shared cyclic jacobiEigen (see the in-memory
        // variant above) — the inline 100-rotation cap diverged for many bands.
        std::vector<double> eigVec( nMsBands * nMsBands, 0.0 );
        std::vector<double> eigVal( nMsBands * nMsBands, 0.0 );
        {
            std::vector<std::vector<float>> A( nMsBands, std::vector<float>( nMsBands, 0.0f ) );
            for ( int i = 0; i < nMsBands; ++i )
                for ( int j = 0; j < nMsBands; ++j )
                    A[static_cast<size_t>( i )][static_cast<size_t>( j )] =
                        static_cast<float>( cov[i][j] );
            std::vector<float> eigenvalues;
            std::vector<std::vector<float>> eigenvectors;
            ImageEnhancement::jacobiEigen( A, nMsBands, eigenvalues, eigenvectors );
            for ( int i = 0; i < nMsBands; ++i )
                for ( int j = 0; j < nMsBands; ++j )
                    eigVec[static_cast<size_t>( i * nMsBands + j )] =
                        eigenvectors[static_cast<size_t>( i )][static_cast<size_t>( j )];
            for ( int i = 0; i < nMsBands; ++i )
                eigVal[static_cast<size_t>( i * nMsBands + i )] = eigenvalues[static_cast<size_t>( i )];
        }

        std::vector<int> eigIdx( nMsBands );
        for ( int i = 0; i < nMsBands; ++i ) eigIdx[i] = i;
        std::sort( eigIdx.begin(), eigIdx.end(), [&]( int a, int b ) {
            return eigVal[a * nMsBands + a] > eigVal[b * nMsBands + b];
        } );

        std::vector<std::vector<double>> V( nMsBands, std::vector<double>( nMsBands ) );
        for ( int i = 0; i < nMsBands; ++i )
            for ( int b = 0; b < nMsBands; ++b )
                V[b][i] = eigVec[b * nMsBands + eigIdx[i]];

        // Sign convention (#611): see the in-memory pcaFusion variant. Without
        // this, a net-negative leading eigenvector substitutes the pan band
        // with inverted sign and every band comes out spatially inverted.
        {
            double colSum = 0;
            for ( int b = 0; b < nMsBands; ++b )
                colSum += V[b][0];
            if ( colSum < 0 )
                for ( int b = 0; b < nMsBands; ++b )
                    V[b][0] = -V[b][0];
        }

        // PC1 mean is mathematically 0 and PC1 stddev is sqrt(lambda1)
        double stdPC1 = std::sqrt( std::max( 0.0, eigVal[eigIdx[0] * nMsBands + eigIdx[0]] ) );
        double stdP = statsP.stddev();
        double scale = ( stdP > 1e-10 ) ? ( stdPC1 / stdP ) : 1.0;
        double meanPC1 = 0.0;
        double meanP = statsP.mean();

        // PASS 2: Stream write transformed PCA tiles
        for ( int r = 0; r < rows; ++r )
        {
            const int yOff = r * tileH;
            const int th = std::min( tileH, h - yOff );
            for ( int c = 0; c < cols; ++c )
            {
                const int xOff = c * tileW;
                const int tw = std::min( tileW, w - xOff );
                const size_t tileSize = static_cast<size_t>( tw ) * th;

                if ( !readPanWindow( xOff, yOff, tw, th, panBuf.data() ) )
                    return false;
                for ( int b = 0; b < nMsBands; ++b )
                {
                    if ( !readMsWindow( b + 1, xOff, yOff, tw, th, msBuf[b].data() ) )
                        return false;
                }

                for ( size_t i = 0; i < tileSize; ++i )
                {
                    if ( sicnu::rs::isNoDataValue( panBuf[i], nodata ) )
                    {
                        for ( int b = 0; b < nMsBands; ++b )
                            outBuf[b][i] = nodata;
                        continue;
                    }

                    bool validMs = true;
                    for ( int b = 0; b < nMsBands; ++b )
                    {
                        if ( msBuf[b][i] == nodata || !std::isfinite( msBuf[b][i] ) )
                        {
                            validMs = false;
                            break;
                        }
                    }
                    if ( !validMs )
                    {
                        for ( int b = 0; b < nMsBands; ++b )
                            outBuf[b][i] = nodata;
                        continue;
                    }

                    std::vector<double> pc( nMsBands, 0.0 );
                    for ( int k = 0; k < nMsBands; ++k )
                    {
                        for ( int b = 0; b < nMsBands; ++b )
                            pc[k] += ( msBuf[b][i] - msMean[b] ) * V[b][k];
                    }

                    // Substitute PC1 with histogram-matched Pan
                    pc[0] = ( panBuf[i] - meanP ) * scale + meanPC1;

                    // Inverse PCA transform: MS = V * PC + msMean
                    for ( int b = 0; b < nMsBands; ++b )
                    {
                        double val = msMean[b];
                        for ( int k = 0; k < nMsBands; ++k )
                            val += V[b][k] * pc[k];
                        outBuf[b][i] = static_cast<float>( val );
                    }
                }

                for ( int b = 0; b < nMsBands; ++b )
                {
                    if ( !outDataset.writeBandWindow( b + 1, xOff, yOff, tw, th, outBuf[b].data() ) )
                        return false;
                }
            }
        }
        // GDALClose is where the GTiff driver reports deferred write
        // failures: the output only counts as kept when the close flushed
        // clean (the guard removes the partial file otherwise) (#617).
        QString closeError;
        if ( !outDataset.closeWithError( &closeError ) )
        {
            if ( errorMessage )
                *errorMessage = closeError.isEmpty()
                                    ? QStringLiteral( "Failed to flush fused output" )
                                    : closeError;
            return false;
        }
        QString publishError;
        if ( !staged->publish( &publishError ) )
        {
            if ( errorMessage )
                *errorMessage = publishError.isEmpty()
                                    ? QStringLiteral( "Failed to publish fused output" )
                                    : publishError;
            return false;
        }
        outputGuard.keep = true;
    return true;
    }
    else if ( params.method == QStringLiteral( "gram_schmidt" ) )
    {
        // 2-PASS TILE STREAMING FOR GRAM-SCHMIDT FUSION
        // Streaming simplification of the in-memory gramSchmidtFusion: PASS 1
        // fits only the synthetic-pan projection
        // coef[b+1][0] = Cov(MS_b, synPan) / Var(synPan); the full modified
        // Gram-Schmidt (residuals against ALL prior GS_j, higher coefficient
        // columns) is not reproduced. PASS 2 applies the classic one-step
        // adjustment MS_b + coef * (histogram-matched pan - synPan).
        StatsAccumulator statsSynPan, statsP;
        std::vector<std::vector<double>> coef( nMsBands + 1, std::vector<double>( nMsBands + 1, 0.0 ) );
        std::vector<double> sumMs( nMsBands, 0.0 );
        double sumSyn = 0.0;
        double sumSynSq = 0.0;
        std::vector<double> sumMsSyn( nMsBands, 0.0 );
        int64_t gsValidCount = 0;

        for ( int r = 0; r < rows; ++r )
        {
            const int yOff = r * tileH;
            const int th = std::min( tileH, h - yOff );
            for ( int c = 0; c < cols; ++c )
            {
                const int xOff = c * tileW;
                const int tw = std::min( tileW, w - xOff );
                const size_t tileSize = static_cast<size_t>( tw ) * th;

                if ( !readPanWindow( xOff, yOff, tw, th, panBuf.data() ) )
                    return false;
                for ( int b = 0; b < nMsBands; ++b )
                {
                    if ( !readMsWindow( b + 1, xOff, yOff, tw, th, msBuf[b].data() ) )
                        return false;
                }

                for ( size_t i = 0; i < tileSize; ++i )
                {
                    if ( sicnu::rs::isNoDataValue( panBuf[i], nodata ) )
                        continue;

                    bool validMs = true;
                    double synVal = 0.0;
                    for ( int b = 0; b < nMsBands; ++b )
                    {
                        if ( msBuf[b][i] == nodata || !std::isfinite( msBuf[b][i] ) )
                        {
                            validMs = false;
                            break;
                        }
                        synVal += msBuf[b][i];
                    }
                    if ( !validMs )
                        continue;

                    synVal /= nMsBands;
                    statsSynPan.add( synVal );
                    statsP.add( panBuf[i] );

                    sumSyn += synVal;
                    sumSynSq += synVal * synVal;
                    for ( int b = 0; b < nMsBands; ++b )
                    {
                        sumMs[b] += msBuf[b][i];
                        sumMsSyn[b] += msBuf[b][i] * synVal;
                    }
                    ++gsValidCount;
                }
            }
        }

        // swarm-review PROC-A1-5: with no valid pixel there is no synthetic-pan
        // variance and no projection coefficient to fit — refuse with a reason
        // rather than publishing an all-void product as a success (the PCA
        // branch already refuses).
        if ( gsValidCount == 0 )
        {
            if ( errorMessage )
                *errorMessage = QStringLiteral(
                    "Gram-Schmidt fusion found no pixel valid in both the pan and MS rasters "
                    "(NoData/NaN everywhere) — cannot fit the projection coefficient" );
            return false;
        }

        if ( gsValidCount > 1 )
        {
            const double invN = 1.0 / static_cast<double>( gsValidCount );
            const double meanSynPass = sumSyn * invN;
            const double varSyn = sumSynSq * invN - meanSynPass * meanSynPass;
            for ( int b = 0; b < nMsBands; ++b )
            {
                const double meanMs = sumMs[b] * invN;
                const double cov = sumMsSyn[b] * invN - meanMs * meanSynPass;
                coef[b + 1][0] = ( std::abs( varSyn ) > 1e-20 ) ? ( cov / varSyn ) : 0.0;
            }
        }

        double stdSyn = statsSynPan.stddev();
        double stdP = statsP.stddev();
        double scale = ( stdP > 1e-10 ) ? ( stdSyn / stdP ) : 1.0;
        double meanSyn = statsSynPan.mean();
        double meanP = statsP.mean();

        // PASS 2: Stream write transformed Gram-Schmidt tiles
        for ( int r = 0; r < rows; ++r )
        {
            const int yOff = r * tileH;
            const int th = std::min( tileH, h - yOff );
            for ( int c = 0; c < cols; ++c )
            {
                const int xOff = c * tileW;
                const int tw = std::min( tileW, w - xOff );
                const size_t tileSize = static_cast<size_t>( tw ) * th;

                if ( !readPanWindow( xOff, yOff, tw, th, panBuf.data() ) )
                    return false;
                for ( int b = 0; b < nMsBands; ++b )
                {
                    if ( !readMsWindow( b + 1, xOff, yOff, tw, th, msBuf[b].data() ) )
                        return false;
                }

                for ( size_t i = 0; i < tileSize; ++i )
                {
                    if ( sicnu::rs::isNoDataValue( panBuf[i], nodata ) )
                    {
                        for ( int b = 0; b < nMsBands; ++b )
                            outBuf[b][i] = nodata;
                        continue;
                    }

                    bool validMs = true;
                    double synVal = 0.0;
                    for ( int b = 0; b < nMsBands; ++b )
                    {
                        if ( msBuf[b][i] == nodata || !std::isfinite( msBuf[b][i] ) )
                        {
                            validMs = false;
                            break;
                        }
                        synVal += msBuf[b][i];
                    }
                    if ( !validMs )
                    {
                        for ( int b = 0; b < nMsBands; ++b )
                            outBuf[b][i] = nodata;
                        continue;
                    }
                    synVal /= nMsBands;

                    float panMatched = static_cast<float>( ( panBuf[i] - meanP ) * scale + meanSyn );
                    double gs0Sub = panMatched;

                    for ( int b = 0; b < nMsBands; ++b )
                    {
                        const int k = b + 1;
                        double val = msBuf[b][i] + coef[k][0] * ( gs0Sub - synVal );
                        outBuf[b][i] = static_cast<float>( val );
                    }
                }

                for ( int b = 0; b < nMsBands; ++b )
                {
                    if ( !outDataset.writeBandWindow( b + 1, xOff, yOff, tw, th, outBuf[b].data() ) )
                        return false;
                }
            }
        }
        // GDALClose is where the GTiff driver reports deferred write
        // failures: the output only counts as kept when the close flushed
        // clean (the guard removes the partial file otherwise) (#617).
        QString closeError;
        if ( !outDataset.closeWithError( &closeError ) )
        {
            if ( errorMessage )
                *errorMessage = closeError.isEmpty()
                                    ? QStringLiteral( "Failed to flush fused output" )
                                    : closeError;
            return false;
        }
        QString publishError;
        if ( !staged->publish( &publishError ) )
        {
            if ( errorMessage )
                *errorMessage = publishError.isEmpty()
                                    ? QStringLiteral( "Failed to publish fused output" )
                                    : publishError;
            return false;
        }
        outputGuard.keep = true;
    return true;
    }

    else if ( params.method == QStringLiteral( "hpf" ) )
    {
        int64_t hpfValidPixels = 0;
        // F15 (ADR 0163): high-pass-filter addition, streaming-consistent.
        // fused = MS + (pan - lowpass(pan)); lowpass = 3x3 box mean with
        // raster-edge normalization. Each tile is read with a 1-px halo so
        // the mean at a pixel never depends on the tile partitioning.
        for ( int r = 0; r < rows; ++r )
        {
            const int yOff = r * tileH;
            const int th = std::min( tileH, h - yOff );
            for ( int c = 0; c < cols; ++c )
            {
                const int xOff = c * tileW;
                const int tw = std::min( tileW, w - xOff );
                const size_t tileSize = static_cast<size_t>( tw ) * th;

                const int hx0 = std::max( 0, xOff - 1 );
                const int hy0 = std::max( 0, yOff - 1 );
                const int hx1 = std::min( w, xOff + tw + 1 );
                const int hy1 = std::min( h, yOff + th + 1 );
                const int hw = hx1 - hx0;
                const int hh = hy1 - hy0;
                std::vector<float> halo( static_cast<size_t>( hw ) * hh );
                if ( !panDataset.readBandWindow( 1, hx0, hy0, hw, hh, halo.data() ) )
                    return false;
                // The halo read bypasses readPanWindow (different window
                // geometry) — wash the pan sentinel here too, or a declared
                // void passes as a valid center/neighbor under the NaN
                // working sentinel (review round-1 F1). ±Inf joins the wash
                // for the same R18-A reason: an Inf neighbour must not poison
                // the box mean of surrounding pixels.
                {
                    for ( size_t hi = 0; hi < halo.size(); ++hi )
                        if ( !std::isfinite( halo[hi] ) )
                            halo[hi] = std::numeric_limits<float>::quiet_NaN();
                        else if ( std::isfinite( panSentinel ) && halo[hi] == panSentinel )
                            halo[hi] = std::numeric_limits<float>::quiet_NaN();
                }
                for ( int b = 0; b < nMsBands; ++b )
                {
                    if ( !readMsWindow( b + 1, xOff, yOff, tw, th, msBuf[b].data() ) )
                        return false;
                }

                for ( int rr = 0; rr < th; ++rr )
                {
                    for ( int cc = 0; cc < tw; ++cc )
                    {
                        const size_t i = static_cast<size_t>( rr ) * tw + cc;
                        // Center sample comes from the halo (this branch never
                        // fills panBuf — the halo already covers every pixel).
                        const int bx = xOff + cc - hx0;
                        const int by = yOff + rr - hy0;
                        const float center = halo[static_cast<size_t>( by ) * hw + bx];
                        if ( sicnu::rs::isNoDataValue( center, nodata ) )
                        {
                            for ( int b = 0; b < nMsBands; ++b )
                                outBuf[b][i] = nodata;
                            continue;
                        }
                        // 3x3 box mean from the halo with edge normalization.
                        double sum = 0.0;
                        int cnt = 0;
                        for ( int dy = -1; dy <= 1; ++dy )
                        {
                            for ( int dx = -1; dx <= 1; ++dx )
                            {
                                const int hxp = bx + dx;
                                const int hyp = by + dy;
                                if ( hxp < 0 || hyp < 0 || hxp >= hw || hyp >= hh )
                                    continue;
                                const float v = halo[static_cast<size_t>( hyp ) * hw + hxp];
                                if ( sicnu::rs::isNoDataValue( v, nodata ) )
                                    continue;
                                sum += v;
                                ++cnt;
                            }
                        }
                        if ( cnt == 0 )
                        {
                            for ( int b = 0; b < nMsBands; ++b )
                                outBuf[b][i] = nodata;
                            continue;
                        }
                        const float highPass =
                            center - static_cast<float>( sum / cnt );

                        bool anyValidMs = false;
                        for ( int b = 0; b < nMsBands; ++b )
                            if ( msBuf[b][i] != nodata && std::isfinite( msBuf[b][i] ) )
                            {
                                anyValidMs = true;
                                break;
                            }
                        if ( anyValidMs )
                            ++hpfValidPixels;

                        for ( int b = 0; b < nMsBands; ++b )
                        {
                            const float msV = msBuf[b][i];
                            if ( sicnu::rs::isNoDataValue( msV, nodata ) )
                                outBuf[b][i] = nodata;
                            else
                                outBuf[b][i] = msV + highPass;
                        }
                    }
                }

                for ( int b = 0; b < nMsBands; ++b )
                {
                    if ( !outDataset.writeBandWindow( b + 1, xOff, yOff, tw, th, outBuf[b].data() ) )
                        return false;
                }
            }
        }
        if ( hpfValidPixels == 0 )
        {
            if ( errorMessage )
                *errorMessage = QStringLiteral(
                    "HPF fusion found no pixel valid in both the pan and MS rasters "
                    "(NoData/NaN/Inf everywhere) — nothing to sharpen" );
            return false;
        }
        // Same close-time flush gate as the other fusion methods.
        QString closeError;
        if ( !outDataset.closeWithError( &closeError ) )
        {
            if ( errorMessage )
                *errorMessage = closeError.isEmpty()
                                    ? QStringLiteral( "Failed to flush fused output" )
                                    : closeError;
            return false;
        }
        QString publishError;
        if ( !staged->publish( &publishError ) )
        {
            if ( errorMessage )
                *errorMessage = publishError.isEmpty()
                                    ? QStringLiteral( "Failed to publish fused output" )
                                    : publishError;
            return false;
        }
        outputGuard.keep = true;
        return true;
    }

    if ( errorMessage )
        *errorMessage = QStringLiteral( "Unsupported native fusion method" );
    return false;
}

bool ImageFusion::processNativeFusion( const QString &panPath, const QString &msPath,
                                       const QString &outputPath,
                                       const NativeFusionParams &params,
                                       QString *errorMessage,
                                       rs::fusion::FusionQualityReport *qualityReport )
{
    if ( !processNativeFusionImpl( panPath, msPath, outputPath, params, errorMessage ) )
        return false;
    if ( params.qualityReportPath.isEmpty() )
        return true;

    // Fidelity report: fused output vs the MS reference resampled onto the
    // fused (pan) grid. This is the full-resolution fidelity form — the
    // Wald degraded pass stays available through the kernel-level
    // evaluateFusionQuality (documented in docs/processing/mosaic_fusion.md).
    GdalDatasetWrapper outDs;
    if ( !outDs.open( outputPath ) )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "quality report: cannot reopen fused output" );
        return false;
    }
    GdalDatasetWrapper msDs;
    if ( !msDs.open( msPath ) )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "quality report: cannot reopen MS raster" );
        return false;
    }

    const auto outGt = outDs.geoTransform();
    const auto msGt = msDs.geoTransform();
    const double outResX = std::abs( outGt[1] );
    const double msResX = std::abs( msGt[1] );
    const double scaleRatio =
        ( msResX > 1e-12 ) ? ( outResX / msResX ) : 1.0;

    const int w = outDs.width();
    const int h = outDs.height();
    const int bands = outDs.bandCount();
    // IHS emits RGB only. Compare each output channel to its selected
    // multispectral source band, including reordered or non-RGB inputs.
    const bool ihs = params.method == QStringLiteral( "ihs" );
    const std::array<int, 3> rgbBands = { params.redIdx + 1, params.greenIdx + 1, params.blueIdx + 1 };
    if ( bands != ( ihs ? 3 : msDs.bandCount() ) )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "quality report: band count mismatch between fused output and MS" );
        return false;
    }

    rs::fusion::FusionQualityAccumulator acc;
    // Q is defined on the global 8×8 grid. Round caller tile sizes up to a
    // multiple of 8 so tile boundaries never realign those windows; the
    // minimum remains the historical 16 pixels.
    const auto alignedQTileSize = []( int requested ) {
        const int v = std::max( 16, requested );
        return ( ( v + 7 ) / 8 ) * 8;
    };
    const int tileW = alignedQTileSize( params.tileWidth <= 0 ? 512 : params.tileWidth );
    const int tileH = alignedQTileSize( params.tileHeight <= 0 ? 512 : params.tileHeight );
    std::vector<float> fusedBuf, refBuf;

    const auto readReferenceWindow = [&]( int outBand, int x, int y, int tw, int th,
                                          float *buf ) -> bool {
        int mx0 = 0, my0 = 0, mw = 0, mh = 0;
        panWindowToMsPixels( outGt, msGt, x, y, tw, th, mx0, my0, mw, mh );
        return msDs.readBandWindowScaled( ihs ? rgbBands[outBand - 1] : outBand,
                                          mx0, my0, mw, mh, buf, tw, th,
                                          std::numeric_limits<float>::quiet_NaN() );
    };

    // Q's C1/C2 stabilizers use the dynamic range of the WHOLE reference
    // band. A one-pass tile accumulator cannot know that range before the
    // first tile, so the report pre-scans the resampled reference once. This
    // keeps memory O(tile) without letting the metric depend on tile size.
    std::vector<double> referenceDynamicRanges( static_cast<size_t>( bands ), 1.0 );
    for ( int b = 1; b <= bands; ++b )
    {
        double referenceMax = 0.0;
        for ( int y = 0; y < h; y += tileH )
        {
            const int th = std::min( tileH, h - y );
            for ( int x = 0; x < w; x += tileW )
            {
                const int tw = std::min( tileW, w - x );
                refBuf.assign( static_cast<size_t>( tw ) * th, 0.0f );
                if ( !readReferenceWindow( b, x, y, tw, th, refBuf.data() ) )
                {
                    if ( errorMessage )
                        *errorMessage = QStringLiteral( "quality report: MS reference read failed" );
                    return false;
                }
                for ( float v : refBuf )
                    if ( std::isfinite( v ) )
                        referenceMax = std::max( referenceMax,
                                                 std::abs( static_cast<double>( v ) ) );
            }
        }
        referenceDynamicRanges[static_cast<size_t>( b - 1 )] = std::max( 1.0, referenceMax );
    }

    for ( int b = 1; b <= bands; ++b )
    {
        acc.beginBand( referenceDynamicRanges[static_cast<size_t>( b - 1 )] );
        for ( int y = 0; y < h; y += tileH )
        {
            const int th = std::min( tileH, h - y );
            for ( int x = 0; x < w; x += tileW )
            {
                const int tw = std::min( tileW, w - x );
                fusedBuf.assign( static_cast<size_t>( tw ) * th, 0.0f );
                if ( !outDs.readBandWindow( b, x, y, tw, th, fusedBuf.data() ) )
                {
                    if ( errorMessage )
                        *errorMessage = QStringLiteral( "quality report: fused read failed" );
                    return false;
                }
                refBuf.assign( static_cast<size_t>( tw ) * th, 0.0f );
                if ( !readReferenceWindow( b, x, y, tw, th, refBuf.data() ) )
                {
                    if ( errorMessage )
                        *errorMessage = QStringLiteral( "quality report: MS reference read failed" );
                    return false;
                }
                acc.addWindow( fusedBuf.data(), refBuf.data(), tw, th );
            }
        }
        acc.endBand();
    }

    const rs::fusion::FusionQualityReport rep = acc.finalize( bands, w, h, scaleRatio );
    if ( qualityReport )
        *qualityReport = rep;
    if ( !rs::fusion::writeTextFileAtomic( params.qualityReportPath.toStdString(),
                                           rep.toJson() ) )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "quality report: write failed" );
        return false;
    }
    return true;
}

