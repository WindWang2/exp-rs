// fusion_quality_report.cpp — F15 Package F implementation (ADR 0163).
#include "operators/algorithms/fusion_quality_report.h"
#include "geospatial/util/atomic_fs.h"

#include "processing/algorithms/pansharpening.h"

#include <QFile>
#include <QString>

#include <json/json.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace rs::fusion {
namespace {

constexpr int kQWindow = 8;
constexpr double kEpsilon = 1e-7;

// Wang & Bovik universal image quality index over non-overlapping 8×8
// windows; incomplete edge windows fall back to a single global window only
// for tiny inputs. @a dynamicRange is the WHOLE reference band's range, not
// the current tile's: the C1/C2 stabilizers must not change with tiling.
void accumulateUniversalQIndex( const float *x, const float *y, int width, int height,
                                double dynamicRange, double *qSum, int64_t *qCount )
{
    const double L = std::max( 1.0, dynamicRange );
    const double C1 = 0.01 * 0.01 * L * L;
    const double C2 = 0.03 * 0.03 * L * L;

    for ( int r0 = 0; r0 + kQWindow <= height || r0 == 0; r0 += kQWindow )
    {
        const int rh = std::min( kQWindow, height - r0 );
        if ( rh <= 0 )
            break;
        for ( int c0 = 0; c0 + kQWindow <= width || c0 == 0; c0 += kQWindow )
        {
            const int cw = std::min( kQWindow, width - c0 );
            if ( cw <= 0 )
                break;
            double mx = 0, my = 0;
            int64_t cnt = 0;
            for ( int r = r0; r < r0 + rh; ++r )
            {
                for ( int c = c0; c < c0 + cw; ++c )
                {
                    const double xv = x[static_cast<size_t>( r ) * width + c];
                    const double yv = y[static_cast<size_t>( r ) * width + c];
                    if ( std::isfinite( xv ) && std::isfinite( yv ) )
                    {
                        mx += xv;
                        my += yv;
                        ++cnt;
                    }
                }
            }
            if ( cnt < 2 )
                continue;
            mx /= cnt;
            my /= cnt;
            double vxx = 0, vyy = 0, vxy = 0;
            for ( int r = r0; r < r0 + rh; ++r )
            {
                for ( int c = c0; c < c0 + cw; ++c )
                {
                    const double xv = x[static_cast<size_t>( r ) * width + c];
                    const double yv = y[static_cast<size_t>( r ) * width + c];
                    if ( std::isfinite( xv ) && std::isfinite( yv ) )
                    {
                        const double dx = xv - mx;
                        const double dy = yv - my;
                        vxx += dx * dx;
                        vyy += dy * dy;
                        vxy += dx * dy;
                    }
                }
            }
            vxx /= ( cnt - 1 );
            vyy /= ( cnt - 1 );
            vxy /= ( cnt - 1 );
            const double denom = ( mx * mx + my * my + C1 ) * ( vxx + vyy + C2 );
            *qSum += ( ( 2 * mx * my + C1 ) * ( 2 * vxy + C2 ) ) / denom;
            ++*qCount;
        }
        if ( r0 + kQWindow > height && r0 != 0 )
            break;
    }
}

std::string number( double v )
{
    if ( !std::isfinite( v ) )
        return "null";
    char buf[32];
    std::snprintf( buf, sizeof( buf ), "%.6g", v );
    return buf;
}

Json::Value jsonNumber( double v )
{
    // jsoncpp's default non-finite infinity spelling is ±1e+9999: syntactic
    // JSON, but semantically a finite avalanche rather than the null contract
    // used for NaN and for violation text. Make the report explicit instead.
    return std::isfinite( v ) ? Json::Value( v ) : Json::Value( Json::nullValue );
}

} // namespace

std::string FusionQualityReport::toJson() const
{
    Json::Value root( Json::objectValue );
    root["schema"] = "exp-rs/fusion-quality-report@1";
    Json::Value wald( Json::objectValue );
    wald["ergas"] = jsonNumber( ergas );
    wald["meanCc"] = jsonNumber( meanCc );
    wald["rmse"] = jsonNumber( rmse );
    wald["ssim"] = jsonNumber( ssim );
    root["wald"] = wald;
    Json::Value indices( Json::objectValue );
    indices["q"] = jsonNumber( qIndex );
    indices["rase"] = jsonNumber( rase );
    root["indices"] = indices;
    Json::Value distortion( Json::objectValue );
    Json::Value meanR( Json::arrayValue );
    Json::Value stdR( Json::arrayValue );
    for ( double v : meanRatio )
        meanR.append( jsonNumber( v ) );
    for ( double v : stdRatio )
        stdR.append( jsonNumber( v ) );
    distortion["meanRatio"] = meanR;
    distortion["stdRatio"] = stdR;
    root["spectralDistortion"] = distortion;
    Json::Value verdict( Json::objectValue );
    verdict["passed"] = passed;
    Json::Value vio( Json::arrayValue );
    for ( const std::string &v : violations )
        vio.append( v );
    verdict["violations"] = vio;
    root["verdict"] = verdict;

    Json::StreamWriterBuilder builder;
    builder["indentation"] = "  ";
    return Json::writeString( builder, root );
}

// ---- Streaming accumulator -------------------------------------------------

void FusionQualityAccumulator::beginBand( double referenceDynamicRange )
{
    band_ = BandAccum{};
    band_.referenceDynamicRange = referenceDynamicRange;
}

void FusionQualityAccumulator::addWindow( const float *x, const float *y, int w, int h )
{
    // EN-01-F16: the "single global window" fallback inside
    // accumulateUniversalQIndex fires per CALL, so an image smaller than the
    // 8x8 Q window must be handed to addWindow as ONE whole-image call —
    // feeding it tile-by-tile would weight tile-local window statistics
    // instead of the whole-image sample. Images at or above 8x8 are immune:
    // their partial edge windows are dropped on the global grid.
    if ( !x || !y || w <= 0 || h <= 0 )
        return;
    const size_t n = static_cast<size_t>( w ) * h;
    int64_t validPairs = 0;
    for ( size_t i = 0; i < n; ++i )
    {
        const double xv = x[i];
        const double yv = y[i];
        if ( std::isfinite( xv ) && std::isfinite( yv ) )
        {
            band_.sx += xv;
            band_.sy += yv;
            band_.sxx += xv * xv;
            band_.syy += yv * yv;
            band_.sxy += xv * yv;
            band_.mse += ( xv - yv ) * ( xv - yv );
            band_.maxY = std::max( band_.maxY, std::abs( yv ) );
            ++band_.n;
            ++validPairs;
        }
    }
    if ( validPairs == 0 )
        return;
    // Q over non-overlapping 8×8 blocks of this window. The caller supplies
    // the whole-band dynamic range up front; each valid 8×8 block contributes
    // one equally weighted sample, so the result is invariant to 8-aligned
    // tiling and sparse windows cannot masquerade as a Q=0 block.
    accumulateUniversalQIndex( x, y, w, h, band_.referenceDynamicRange,
                               &band_.qSum, &band_.qWindows );
}

void FusionQualityAccumulator::endBand()
{
    bands_.push_back( band_ );
    band_ = BandAccum{};
}

FusionQualityReport FusionQualityAccumulator::finalize( int bandCount, int width, int height,
                                                        double scaleRatio,
                                                        const FusionQualityThresholds &thresholds )
{
    FusionQualityReport report;
    auto violate = [&report]( const std::string &m ) { report.violations.push_back( m ); };

    if ( width <= 0 || height <= 0 )
        violate( "invalid dimensions" );
    if ( bandCount <= 0 )
        violate( "no bands provided" );
    if ( static_cast<int>( bands_.size() ) != bandCount )
        violate( "band count mismatch between fused and reference (" +
                 std::to_string( bands_.size() ) + " vs " + std::to_string( bandCount ) + ")" );
    // EN-01-F17: evaluateFusionQuality() already rejects a non-finite or
    // non-positive scale ratio; the streaming finalize() entry must apply
    // the same gate, or a NaN ratio would flow into ERGAS and compare false
    // against every threshold.
    if ( !std::isfinite( scaleRatio ) || scaleRatio <= 0.0 )
        violate( "invalid scale ratio for ERGAS" );
    if ( !report.violations.empty() )
    {
        report.passed = false;
        return report;
    }

    double mseSum = 0.0, qSum = 0.0, refMeanSum = 0.0;
    int qBands = 0;
    double ergasTermSum = 0.0;
    double ccSum = 0.0;
    int ergasBands = 0;
    int validStatsBands = 0;
    report.meanRatio.assign( static_cast<size_t>( bandCount ), 1.0 );
    report.stdRatio.assign( static_cast<size_t>( bandCount ), 1.0 );
    double rmseSum = 0.0;
    double rmseSqSum = 0.0;

    for ( int b = 0; b < bandCount; ++b )
    {
        const BandAccum &acc = bands_[static_cast<size_t>( b )];
        if ( acc.n == 0 )
        {
            violate( "band " + std::to_string( b ) + " has no valid pixels" );
            continue;
        }
        ++validStatsBands;
        const double mx = acc.sx / acc.n;
        const double my = acc.sy / acc.n;
        const double vx = std::max( 0.0, acc.sxx / acc.n - mx * mx );
        const double vy = std::max( 0.0, acc.syy / acc.n - my * my );
        const double cov = acc.sxy / acc.n - mx * my;
        const double rmse = std::sqrt( acc.mse / acc.n );
        const bool meanRatioUndefined = ( my == 0.0 );
        const bool referenceConstant = !( vy > 1e-300 );
        const bool fusedConstant = !( vx > 1e-300 );
        // 0/0 contrast is neutral, not a failure: when both sides are
        // constant there is no contrast to amplify or attenuate. Any level
        // difference is still caught by meanRatio/RMSE. A varying fused band
        // against a constant reference remains an explicit failure.
        const bool stdRatioUndefined = referenceConstant && !fusedConstant;
        report.meanRatio[static_cast<size_t>( b )] =
            meanRatioUndefined ? std::numeric_limits<double>::quiet_NaN() : mx / my;
        report.stdRatio[static_cast<size_t>( b )] =
            referenceConstant && fusedConstant ? 1.0
            : stdRatioUndefined ? std::numeric_limits<double>::quiet_NaN()
                                : std::sqrt( vx ) / std::sqrt( vy );
        if ( meanRatioUndefined )
        {
            violate( "band " + std::to_string( b ) +
                     " reference mean is zero — mean ratio undefined" );
        }
        if ( stdRatioUndefined )
        {
            violate( "band " + std::to_string( b ) +
                     " reference is constant but fused output varies — std ratio undefined" );
        }
        refMeanSum += my;
        mseSum += acc.mse;
        rmseSum += rmse;
        rmseSqSum += rmse * rmse;
        if ( acc.qWindows > 0 )
        {
            qSum += acc.qSum / acc.qWindows;
            ++qBands;
        }
        // ERGAS is undefined at a zero reference mean, but dropping the band
        // silently improves the scene score. Keep every valid band in the
        // denominator with the same epsilon floor as the Wald metrics kernel.
        const double ergasMean = std::abs( my ) > kEpsilon ? my : kEpsilon;
        ergasTermSum += ( rmse / ergasMean ) * ( rmse / ergasMean );
        ++ergasBands;
        // Pearson CC from the accumulated moments. Zero-variance inputs
        // (constant bands) make CC undefined: treat exact agreement as CC=1
        // and any disagreement as CC=0 so degenerate rasters are judged
        // honestly instead of tripping the guard.
        const double denom = std::sqrt( vx * vy );
        if ( denom > 1e-300 )
            ccSum += cov / denom;
        else
            ccSum += std::sqrt( acc.mse / acc.n ) <= 1e-9 * ( 1.0 + std::abs( my ) ) ? 1.0
                                                                                    : 0.0;
    }

    const double validBandCountD = static_cast<double>( validStatsBands );
    // F-S-processing-algorithms-04-03 (#2160): published RASE uses the RMS of
    // per-band RMSEs, not their arithmetic mean — the mean systematically
    // under-reported RASE. report.rmse keeps its documented mean meaning.
    // Bands with no valid samples already carry an explicit violation; do not
    // silently count them as zero-quality bands in the aggregate statistics.
    const double rmseRms = validStatsBands > 0 ? std::sqrt( rmseSqSum / validBandCountD ) : 0.0;
    report.rmse = validStatsBands > 0 ? rmseSum / validBandCountD : 0.0;
    report.meanCc = validStatsBands > 0 ? ccSum / validBandCountD : 0.0;
    report.qIndex = qBands > 0 ? qSum / qBands : 0.0;
    report.ergas = ergasBands > 0
                       ? 100.0 * scaleRatio * std::sqrt( ergasTermSum / ergasBands )
                       : 0.0;
    // SSIM global form per band, averaged (dynamic range L = per-band running
    // max of the reference, the standard stabilizer choice).
    double ssimSum = 0.0;
    for ( int b = 0; b < bandCount; ++b )
    {
        const BandAccum &acc = bands_[static_cast<size_t>( b )];
        if ( acc.n == 0 )
            continue;
        const double L = std::max( 1.0, acc.maxY );
        const double C1 = ( 0.01 * L ) * ( 0.01 * L );
        const double C2 = ( 0.03 * L ) * ( 0.03 * L );
        const double mx = acc.sx / acc.n;
        const double my = acc.sy / acc.n;
        const double vx = std::max( 0.0, acc.sxx / acc.n - mx * mx );
        const double vy = std::max( 0.0, acc.syy / acc.n - my * my );
        const double cov = acc.sxy / acc.n - mx * my;
        ssimSum += ( ( 2 * mx * my + C1 ) * ( 2 * cov + C2 ) ) /
                   ( ( mx * mx + my * my + C1 ) * ( vx + vy + C2 ) );
    }
    report.ssim = validStatsBands > 0 ? ssimSum / validBandCountD : 0.0;

    const double refMean = validStatsBands > 0 ? refMeanSum / validBandCountD : 0.0;
    if ( std::abs( refMean ) > 1e-12 )
        report.rase = 100.0 / refMean * rmseRms;
    else if ( validStatsBands > 0 )
    {
        // EN-01-F17: leaving the default rase = 0 on a degenerate aggregate
        // reference mean (per-band means can cancel even when none is exactly
        // 0) reads as a perfect score — flag the metric as undefined instead
        // of failing open.
        violate( "reference mean is zero — RASE undefined" );
    }

    if ( report.ergas > thresholds.maxErgas )
        violate( "ERGAS " + number( report.ergas ) + " exceeds the limit " +
                 number( thresholds.maxErgas ) );
    if ( report.meanCc < thresholds.minMeanCc )
        violate( "mean CC " + number( report.meanCc ) + " below the floor " +
                 number( thresholds.minMeanCc ) );
    if ( report.qIndex < thresholds.minQ )
        violate( "Q index " + number( report.qIndex ) + " below the floor " +
                 number( thresholds.minQ ) );
    for ( int b = 0; b < bandCount; ++b )
    {
        if ( std::abs( report.meanRatio[static_cast<size_t>( b )] - 1.0 ) >
             thresholds.maxMeanRatioDeviation )
            violate( "band " + std::to_string( b ) + " mean ratio " +
                     number( report.meanRatio[static_cast<size_t>( b )] ) +
                     " deviates more than " + number( thresholds.maxMeanRatioDeviation ) +
                     " from 1 (spectral shift)" );
        if ( std::abs( report.stdRatio[static_cast<size_t>( b )] - 1.0 ) >
             thresholds.maxStdRatioDeviation )
            violate( "band " + std::to_string( b ) + " std ratio " +
                     number( report.stdRatio[static_cast<size_t>( b )] ) +
                     " deviates more than " + number( thresholds.maxStdRatioDeviation ) +
                     " from 1 (contrast drift)" );
    }
    report.passed = report.violations.empty();
    return report;
}

FusionQualityReport evaluateFusionQuality( const std::vector<const float *> &degradedFusedBands,
                                           const std::vector<const float *> &originalMsBands,
                                           int width, int height, double scaleRatio,
                                           const FusionQualityThresholds &thresholds )
{
    // EN-01-F17: a non-finite or non-positive scale ratio poisons ERGAS
    // silently — NaN compares false against every threshold, so the report
    // would carry no violation at all. Reject it up front through the same
    // violation channel as the other degenerate inputs.
    if ( !std::isfinite( scaleRatio ) || scaleRatio <= 0.0 )
    {
        FusionQualityReport report;
        report.violations.push_back( "invalid scale ratio for ERGAS" );
        report.passed = false;
        return report;
    }

    // Degenerate inputs surface as violations through the same finalize path.
    if ( degradedFusedBands.size() != originalMsBands.size() || degradedFusedBands.empty() ||
         width <= 0 || height <= 0 )
    {
        FusionQualityReport report;
        if ( width <= 0 || height <= 0 )
            report.violations.push_back( "invalid dimensions" );
        else if ( degradedFusedBands.empty() )
            report.violations.push_back( "no bands provided" );
        else
            report.violations.push_back( "band count mismatch between fused and reference (" +
                                         std::to_string( degradedFusedBands.size() ) + " vs " +
                                         std::to_string( originalMsBands.size() ) + ")" );
        report.passed = false;
        return report;
    }

    FusionQualityAccumulator acc;
    for ( size_t b = 0; b < degradedFusedBands.size(); ++b )
    {
        double referenceMax = 0.0;
        const size_t pixelCount = static_cast<size_t>( width ) * height;
        for ( size_t i = 0; i < pixelCount; ++i )
        {
            const double yv = originalMsBands[b][i];
            if ( std::isfinite( yv ) )
                referenceMax = std::max( referenceMax, std::abs( yv ) );
        }
        acc.beginBand( std::max( 1.0, referenceMax ) );
        acc.addWindow( degradedFusedBands[b], originalMsBands[b], width, height );
        acc.endBand();
    }
    return acc.finalize( static_cast<int>( degradedFusedBands.size() ), width, height,
                         scaleRatio, thresholds );
}

bool writeTextFileAtomic( const std::string &path, const std::string &content,
                          std::string *errorMessage )
{
    // Write to a sibling temp file, then rename over the target: readers of
    // `path` only ever see a complete file, and a crash leaves the previous
    // artifact (or nothing) behind — never a truncated one.
    const QString qPath = QString::fromStdString( path );
    const QString tmpPath = qPath + QStringLiteral( ".tmp" );

    QFile file( tmpPath );
    if ( !file.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
    {
        if ( errorMessage )
            *errorMessage = "cannot open " + tmpPath.toStdString() + " for writing";
        return false;
    }
    const QByteArray bytes( content.data(), static_cast<qsizetype>( content.size() ) );
    if ( file.write( bytes ) != bytes.size() )
    {
        file.close();
        file.remove();
        if ( errorMessage )
            *errorMessage = "short write on " + tmpPath.toStdString();
        return false;
    }
    if ( !file.flush() || file.error() != QFileDevice::NoError )
    {
        const QString flushError = file.errorString();
        file.close();
        file.remove();
        if ( errorMessage )
            *errorMessage = "flush failed on " + tmpPath.toStdString() +
                            ( flushError.isEmpty() ? std::string() : ": " + flushError.toStdString() );
        return false;
    }
    file.close();

    // EN-01-F04: atomic replace on every platform — the Windows fallback
    // this supersedes removed the old report before renaming, so a failed
    // rename destroyed the previous artifact.
    if ( sicnu::geo::atomic_fs::renameReplaceQuiet( tmpPath.toUtf8().toStdString(), path ) )
        return true;
    QFile::remove( tmpPath );
    if ( errorMessage )
        *errorMessage = "rename " + tmpPath.toStdString() + " -> " + path + " failed";
    return false;
}

} // namespace rs::fusion
