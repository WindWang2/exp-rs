/***************************************************************************
 * rs_change_streaming.cpp  —  Shared tile-streaming change-detection kernel
 ***************************************************************************/
#include "rs_change_streaming.h"

#include "operators/framework/rs_operator_error.h"
#include "operators/algorithms/change_detection.h"
#include "data/raster/math_utils.h"
#include "operators/algorithms/ir_mad_kernels.h"
#include "data/raster/gdal_cell_geometry.h"
#include "geospatial/util/atomic_fs.h"

#include <QCryptographicHash>
#include <QFile>
#include <QString>

#include <gdal.h>
#include <ogr_srs_api.h>
#include <opencv2/core.hpp>

#include <json/writer.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

namespace sicnu::operators::rs {

namespace {

constexpr int kTileDim = 256;
constexpr int kMaskHistogramBins = 65536;

// Geographic-CRS test: single owner in processing/gdal/gdal_cell_geometry.
using sicnu::processing::gdal_util::isGeographicCrs;

struct DatasetFileGuard
{
    GDALDatasetH ds = nullptr;
    std::string path;
    bool committed = false;

    ~DatasetFileGuard()
    {
        if ( ds )
        {
            GDALClose( ds );
            ds = nullptr;
        }
        if ( !committed && !path.empty() )
        {
            QFile::remove( QString::fromStdString( path ) );
        }
    }
};

ChangeDetection::MorphOp morphOpFromName( const std::string &name )
{
    if ( name == "erode" ) return ChangeDetection::MorphOp::Erode;
    if ( name == "dilate" ) return ChangeDetection::MorphOp::Dilate;
    if ( name == "open" ) return ChangeDetection::MorphOp::Open;
    if ( name == "close" ) return ChangeDetection::MorphOp::Close;
    return ChangeDetection::MorphOp::None;
}

/// swarm-review OPS-RS-3: the alreadyPublished recovery path re-parses stats
/// from raster metadata; std::stod throws a bare std::invalid_argument on a
/// corrupt value, which escapes the operator's typed-error contract. Parse
/// with strtod and convert garbage into a typed RSOperatorError instead.
double parsePublishedStat( const char *raw, const char *key, const std::string &outputPath )
{
    if ( !raw || !*raw )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               std::string( "Published change metadata " ) + key
                                   + " is empty (" + outputPath + ")" );
    const std::string text( raw );
    const char *begin = text.c_str();
    char *end = nullptr;
    const double value = std::strtod( begin, &end );
    if ( end == begin || *end != '\0' || !std::isfinite( value ) )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               std::string( "Published change metadata " ) + key
                                   + " is not a finite number: '" + text + "' ("
                                   + outputPath + ")" );
    return value;
}

/// Same disciplined parse for the unsigned pixel counts
/// persisted on a published change mask.
std::uint64_t parsePublishedCount( const char *raw, const char *key, const std::string &outputPath )
{
    if ( !raw || !*raw )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               std::string( "Published change metadata " ) + key
                                   + " is empty (" + outputPath + ")" );
    const std::string text( raw );
    const char *begin = text.c_str();
    char *end = nullptr;
    const unsigned long long value = std::strtoull( begin, &end, 10 );
    if ( end == begin || *end != '\0' )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               std::string( "Published change metadata " ) + key
                                   + " is not an unsigned integer: '" + text + "' ("
                                   + outputPath + ")" );
    return static_cast<std::uint64_t>( value );
}

/// Stable digest of the run's canonical parameters (same input as the chunk
/// journal's inputIdentity: Json::FastWriter bytes). Persisted on the
/// published artifact so an execution-cache hit can verify the artifact on
/// disk still IS the product of this parameterization — several
/// parameterizations can legitimately share one output path, and the last
/// writer wins on disk.
std::string changeRunIdentityDigest( const Json::Value &canonicalParams )
{
    Json::FastWriter writer; // fixed formatting: same value => same bytes
    const QByteArray bytes = writer.write( canonicalParams ).c_str();
    return QCryptographicHash::hash( bytes, QCryptographicHash::Sha1 )
        .toHex()
        .toStdString();
}

// --- Streaming IR-MAD math -------------------------------------------------
//
// The IR-MAD-specific numerics (sqrt-inverse, the Chi-square survival
// function) are owned by processing/algorithms/ir_mad_kernels.h; the
// streaming path calls the same compiled functions the kernel uses, which is
// what keeps the streamed iteration bit-for-bit identical to
// ChangeDetection::irMadChange (verified by the operator tests against the
// kernel as oracle).

/// Per-pixel IR-MAD Chi-square for one iteration's canonical variates:
/// Z = sum_k (u_k - v_k)^2 / varMad_k with u = A^T (x - meanX),
/// v = B^T (y - meanY). @a beforeBip / @a afterBip are BIP tiles and @p p the
/// in-tile pixel index; the caller has checked the pixel's validity. Same
/// operation order as ChangeDetection::irMadChange's transform loops.
double irMadPixelChiSquare( const float *beforeBip, const float *afterBip,
                            const cv::Mat &A, const cv::Mat &Bmat,
                            const std::vector<double> &meanX, const std::vector<double> &meanY,
                            const std::vector<double> &varMad,
                            int bandCount, size_t p )
{
    const size_t B = static_cast<size_t>( bandCount );
    double chiSquare = 0.0;
    for ( int k = 0; k < bandCount; ++k )
    {
        double uk = 0.0, vk = 0.0;
        for ( int a = 0; a < bandCount; ++a )
        {
            uk += A.at<double>( a, k ) * ( static_cast<double>( beforeBip[p * B + static_cast<size_t>( a )] ) - meanX[static_cast<size_t>( a )] );
            vk += Bmat.at<double>( a, k ) * ( static_cast<double>( afterBip[p * B + static_cast<size_t>( a )] ) - meanY[static_cast<size_t>( a )] );
        }
        const double m = uk - vk;
        chiSquare += ( m * m ) / varMad[static_cast<size_t>( k )];
    }
    return chiSquare;
}

/**
 * Reads one tile of both datasets into band-interleaved-by-pixel buffers
 * (bip[p * bandCount + band]). @p beforeBands / @p afterBands are parallel
 * 1-based band lists (same length); single-band metrics pass the configured
 * before/after band, multi-band metrics pass 1..bandCount on both. Called only
 * with in-extent windows — edge tiles are clamped to the remaining width/height
 * by the caller. Declared NoData sentinels and non-finite pixels are NaN-ized
 * (matching GdalDatasetWrapper::readBandMasked, #444/#679). Returns false on
 * any failed band read.
 */
bool readTileBip( const GdalDatasetWrapper &beforeDs, const GdalDatasetWrapper &afterDs,
                  const std::vector<int> &beforeBands, const std::vector<int> &afterBands,
                  int xOff, int yOff, int w, int h,
                  std::vector<float> &beforeBip, std::vector<float> &afterBip,
                  std::vector<float> &bandScratch )
{
    const int bandCount = static_cast<int>( beforeBands.size() );
    const size_t tilePixels = static_cast<size_t>( w ) * h;
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto readBand = [&]( const GdalDatasetWrapper &ds, int bandNumber ) {
        const auto band = GDALGetRasterBand( ds.dataset(), bandNumber );
        if ( !band )
            return false;
        // A fresh, read-only TIFF can decode a whole native Float32 block
        // straight into scratch. RasterIO also caches a copy of each block.
        if ( GDALGetRasterAccess( band ) == GA_ReadOnly && GDALGetRasterDataType( band ) == GDT_Float32
             && std::strcmp( GDALGetDriverShortName( GDALGetDatasetDriver( ds.dataset() ) ), "GTiff" ) == 0 )
        {
            int blockW = 0, blockH = 0;
            GDALGetBlockSize( band, &blockW, &blockH );
            if ( blockW == w && blockH == h && xOff % w == 0 && yOff % h == 0 )
                return GDALReadBlock( band, xOff / w, yOff / h, bandScratch.data() ) == CE_None;
        }
        return ds.readBandWindow( bandNumber, xOff, yOff, w, h, bandScratch.data() );
    };
    for ( int b = 0; b < bandCount; ++b )
    {
        const int bb = beforeBands[static_cast<size_t>( b )];
        const int ab = afterBands[static_cast<size_t>( b )];
        if ( !readBand( beforeDs, bb ) )
            return false;
        {
            // Sentinel normalization fused with the BIP scatter (one pass per
            // band instead of normalize-then-scatter; identical values).
            bool hasNd = false;
            double nd = beforeDs.bandNoDataValue( bb, &hasNd );
            const float ndF = static_cast<float>( nd );
            for ( size_t p = 0; p < tilePixels; ++p ) {
                float v = bandScratch[p];
                // Normalizes exactly when the original declared: a finite
                // sentinel (#444 float-space compare) or ANY non-finite
                // sample — the ±inf sentinel case sweeps every non-finite
                // value (#720). With no declared NoData the pass copies.
                if ( hasNd && ( !std::isfinite( v ) || v == ndF ) )
                    v = nan;
                beforeBip[p * static_cast<size_t>( bandCount ) + static_cast<size_t>( b )] = v;
            }
        }
        if ( !readBand( afterDs, ab ) )
            return false;
        {
            // Fused normalize + scatter — see the before-copy comment above.
            bool hasNd = false;
            double nd = afterDs.bandNoDataValue( ab, &hasNd );
            const float ndF = static_cast<float>( nd );
            for ( size_t p = 0; p < tilePixels; ++p ) {
                float v = bandScratch[p];
                // Fused normalize + scatter — see the before-copy comment.
                if ( hasNd && ( !std::isfinite( v ) || v == ndF ) )
                    v = nan;
                afterBip[p * static_cast<size_t>( bandCount ) + static_cast<size_t>( b )] = v;
            }
        }
    }
    return true;
}

/**
 * Derives a binary change mask from the magnitude raster written to
 * @a magPath: streaming histogram + Welford stats → threshold strategy →
 * full-resolution mask → morphological cleanup → connected-component filter →
 * Byte output with change metadata. Shared by every metric's mask path so the
 * threshold/cleanup semantics live in exactly one place.
 *
 * @return the effective threshold and the changed/evaluated pixel counts
 *         computed from the in-memory mask (255 = NoData, 1 = changed).
 */
MaskDerivation writeMaskFromMagnitude( const std::string &magPath, const GdalDatasetWrapper &beforeDs,
                                       int width, int height, const ChangeStreamingOptions &opts,
                                       const StreamingMagnitudeStats &magStats,
                                       RSOperatorContext &context,
                                       const Json::Value &runIdentityParams )
{
    constexpr int tile = kTileDim;
    const size_t maxTilePixels = static_cast<size_t>( tile ) * tile;
    std::vector<float> tileBuf( maxTilePixels );

    // Re-open the temp magnitude raster read-only and build the histogram
    // (min/max are final after the write pass, so binning is exact).
    GdalDatasetWrapper magDs;
    if ( !magDs.open( QString::fromStdString( magPath ) ) )
    {
        throw RSOperatorError( ErrorCode::GdalError,
                               "Failed to reopen magnitude raster for masking" );
    }
    // In the threshold path magPath IS the original input, whose declared
    // NoData (e.g. -9999) must map to the mask's NoData (255), not compare
    // against the threshold as a value (#612). The magnitude raster's own
    // NoData is NaN, so this conversion is a no-op there.
    bool magHasNodata = false;
    const float magNodataF = [&]() {
        const double nd = magDs.bandNoDataValue( 1, &magHasNodata );
        return ( magHasNodata && std::isfinite( nd ) ) ? static_cast<float>( nd )
                                                       : std::numeric_limits<float>::quiet_NaN();
    }();
    const auto normalizeTile = [&]( std::vector<float> &buf, size_t n ) {
        if ( !magHasNodata || !std::isfinite( magNodataF ) )
            return;
        for ( size_t p = 0; p < n; ++p )
            if ( buf[p] == magNodataF )
                buf[p] = std::numeric_limits<float>::quiet_NaN();
    };
    std::vector<double> hist( static_cast<size_t>( kMaskHistogramBins ), 0.0 );
    size_t histFinite = 0;
    const double magRange = magStats.maxVal - magStats.minVal;
    if ( magStats.validCount > 0 && magRange > 0.0 )
    {
        for ( int y = 0; y < height; y += tile )
        {
            const int h = std::min( tile, height - y );
            for ( int x = 0; x < width; x += tile )
            {
                const int w = std::min( tile, width - x );
                const size_t n = static_cast<size_t>( w ) * h;
                context.throwIfCancelled();
                if ( !magDs.readBandWindow( 1, x, y, w, h, tileBuf.data() ) )
                {
                    throw RSOperatorError( ErrorCode::GdalError,
                                           "Failed to read magnitude tile" );
                }
                normalizeTile( tileBuf, n );
                for ( size_t p = 0; p < n; ++p )
                {
                    const double v = tileBuf[p];
                    if ( !std::isfinite( v ) )
                        continue;
                    ++histFinite;
                    // Shared binning convention (ChangeDetection::histogramBin).
                    ++hist[static_cast<size_t>( ChangeDetection::histogramBin(
                        v, magStats.minVal, magRange, kMaskHistogramBins ) )];
                }
            }
        }
    }

    float thresholdUsed = opts.threshold;
    // When every finite magnitude is identical (range == 0) there is nothing
    // to bin; otsu/percentile reduce to that single value.
    const bool invariant = magStats.validCount > 0 && magRange <= 0.0;
    if ( opts.thresholdMethod == "otsu" )
    {
        if ( invariant )
        {
            // Every finite magnitude is identical: the "threshold" IS that
            // value and a >= mask would mark 100% of the scene changed. A
            // variance-free magnitude cannot pick an automatic threshold —
            // refuse instead of fabricating an all-changed mask (#2160).
            throw RSOperatorError(
                ErrorCode::InvalidParameter,
                "change magnitude has no variance over the valid pixels; an automatic "
                "threshold is undefined — pass an explicit threshold");
        }
        else
        {
            float t = opts.threshold;
            if ( ChangeDetection::otsuThresholdFromHistogram( magStats.minVal, magStats.maxVal,
                                                              hist, histFinite, &t ) )
                thresholdUsed = t;
        }
    }
    else if ( opts.thresholdMethod == "percentile" )
    {
        if ( invariant )
        {
            throw RSOperatorError(
                ErrorCode::InvalidParameter,
                "change magnitude has no variance over the valid pixels; a percentile "
                "threshold is undefined — pass an explicit threshold");
        }
        else
        {
            float t = opts.threshold;
            if ( ChangeDetection::percentileThresholdFromHistogram( magStats.minVal, magStats.maxVal,
                                                                    hist, histFinite,
                                                                    opts.percentile, &t ) )
                thresholdUsed = t;
        }
    }
    else if ( opts.thresholdMethod == "statistical" )
    {
        if ( magStats.validCount >= 2 && magStats.stddev() > 0.0 )
        {
            thresholdUsed = static_cast<float>(
                magStats.mean + opts.statisticalK * magStats.stddev() );
        }
        else
        {
            context.logWarning(
                "statistical threshold: not enough varying finite values; "
                "falling back to the manual threshold" );
        }
    }

    // Full-resolution mask (the mask path's pre-existing behavior): threshold
    // the magnitude tile-by-tile into a byte mask.
    const size_t pixelCount = static_cast<size_t>( width ) * height;
    // OCR-D-007: fail-closed before a multi-gigabyte allocation. Matches the
    // int32 pixel ceiling used by the other mask-producing path in this file.
    if ( pixelCount == 0
         || pixelCount > static_cast<size_t>( std::numeric_limits<std::int32_t>::max() ) )
    {
        throw RSOperatorError(
            ErrorCode::InvalidParameter,
            "full-resolution change mask exceeds the 2^31 pixel budget "
            "(or has empty geometry); refuse rather than allocate" );
    }
    std::vector<uint8_t> mask;
    try
    {
        mask.assign( pixelCount, 0 );
    }
    catch ( const std::bad_alloc & )
    {
        throw RSOperatorError(
            ErrorCode::InvalidParameter,
            "full-resolution change mask allocation failed (raster too large)" );
    }
    std::vector<uint8_t> tileMask( maxTilePixels );
    for ( int y = 0; y < height; y += tile )
    {
        const int h = std::min( tile, height - y );
        for ( int x = 0; x < width; x += tile )
        {
            const int w = std::min( tile, width - x );
            const size_t n = static_cast<size_t>( w ) * h;
            context.throwIfCancelled();
            if ( !magDs.readBandWindow( 1, x, y, w, h, tileBuf.data() ) )
            {
                throw RSOperatorError( ErrorCode::GdalError,
                                       "Failed to read magnitude tile" );
            }
            normalizeTile( tileBuf, n );
            if ( !ChangeDetection::changeMask( tileBuf.data(), tileMask.data(), n, thresholdUsed ) )
            {
                throw RSOperatorError( ErrorCode::ComputationError,
                                       "Change mask computation failed" );
            }
            for ( int dy = 0; dy < h; ++dy )
            {
                std::copy_n( tileMask.data() + static_cast<size_t>( dy ) * w, w,
                             mask.data() + static_cast<size_t>( y + dy ) * width + x );
            }
        }
    }
    magDs.close();

    ChangeDetection::morphologicalCleanup( mask.data(), width, height,
                                           opts.cleanupIterations,
                                           morphOpFromName( opts.cleanup ) );
    if ( opts.minAreaPixels > 0
         && !ChangeDetection::connectedComponentFilter( mask.data(), width, height,
                                                        static_cast<size_t>( opts.minAreaPixels ) ) )
    {
        throw RSOperatorError( ErrorCode::ComputationError,
                               "Connected-component filter failed" );
    }

    context.reportProgress( 0.9, "Writing change mask" );
    // EN-10-F06: create at the final path truncates a previous mask, and
    // the failure guard then deletes that path. Stage, and publish only
    // after a successful flush.
    const std::string stagedMask =
        sicnu::geo::atomic_fs::reservedStagedPathFor( opts.outputPath );
    QString maskErr;
    GDALDatasetH maskDs = createOutputTiff( QString::fromStdString( stagedMask ), width, height,
                                            1, static_cast<int>( GDT_Byte ),
                                            beforeDs.geoTransform(), beforeDs.projection(), &maskErr );
    if ( !maskDs )
    {
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "Failed to create change mask: " + maskErr.toStdString() );
    }
    DatasetFileGuard maskGuard{ maskDs, stagedMask, false };
    GDALRasterBandH maskBand = GDALGetRasterBand( maskDs, 1 );
    if ( maskBand )
    {
        GDALSetRasterNoDataValue( maskBand, 255.0 );
    }
    const CPLErr writeErr = GDALRasterIO( maskBand, GF_Write, 0, 0, width, height,
                                          mask.data(), width, height, GDT_Byte, 0, 0 );
    // Changed-pixel statistics from the in-memory mask (255 = NoData).
    MaskDerivation derived;
    derived.thresholdUsed = thresholdUsed;
    for ( const uint8_t v : mask )
    {
        if ( v == 255 )
            continue;
        ++derived.evaluated;
        if ( v == 1 )
            ++derived.changed;
    }
    GDALSetMetadataItem( maskDs, "SICNU_CHANGE_METHOD", opts.methodLabel.c_str(), nullptr );
    GDALSetMetadataItem( maskDs, "SICNU_CHANGE_IDENTITY",
                         changeRunIdentityDigest( runIdentityParams ).c_str(), nullptr );
    GDALSetMetadataItem( maskDs, "SICNU_CHANGE_THRESHOLD",
                         QString::number( thresholdUsed, 'g', 10 ).toUtf8().constData(), nullptr );
    // Full stat set + counts so an execution-cache hit (alreadyPublished) can
    // return a result identical to the run that actually computed: the
    // magnitude temp is deleted right after this call, the mask raster is the
    // only durable record. 'g',17 round-trips a double exactly.
    GDALSetMetadataItem( maskDs, "SICNU_CHANGE_MEAN",
                         QString::number( magStats.mean, 'g', 17 ).toUtf8().constData(), nullptr );
    GDALSetMetadataItem( maskDs, "SICNU_CHANGE_STDDEV",
                         QString::number( magStats.stddev(), 'g', 17 ).toUtf8().constData(), nullptr );
    GDALSetMetadataItem( maskDs, "SICNU_CHANGE_MIN",
                         QString::number( magStats.minVal, 'g', 17 ).toUtf8().constData(), nullptr );
    GDALSetMetadataItem( maskDs, "SICNU_CHANGE_MAX",
                         QString::number( magStats.maxVal, 'g', 17 ).toUtf8().constData(), nullptr );
    GDALSetMetadataItem( maskDs, "SICNU_CHANGE_CHANGED",
                         QByteArray::number( static_cast<qulonglong>( derived.changed ) ).constData(),
                         nullptr );
    GDALSetMetadataItem( maskDs, "SICNU_CHANGE_EVALUATED",
                         QByteArray::number( static_cast<qulonglong>( derived.evaluated ) ).constData(),
                         nullptr );
    if ( opts.minAreaPixels > 0 )
    {
        GDALSetMetadataItem( maskDs, "SICNU_CHANGE_MIN_AREA",
                             QByteArray::number( opts.minAreaPixels ).constData(), nullptr );
    }
    const CPLErr closeErr = GDALClose( maskDs );
    maskGuard.ds = nullptr;
    if ( writeErr != CE_None || closeErr != CE_None )
    {
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "Failed to write change mask: " + opts.outputPath );
    }
    try
    {
        sicnu::geo::atomic_fs::publishStagedFile( stagedMask, opts.outputPath );
    }
    catch ( const sicnu::geo::GeoError &e )
    {
        sicnu::geo::atomic_fs::discardStaged( stagedMask );
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "Failed to publish change mask: " + std::string( e.what() ) );
    }
    maskGuard.committed = true;
    return derived;
}

} // anonymous namespace

Json::Value runChangeStreaming( const GdalDatasetWrapper &beforeDs,
                                const GdalDatasetWrapper &afterDs,
                                int width, int height, ChangeMetric metric,
                                const ChangeStreamingOptions &opts,
                                RSOperatorContext &context )
{
    constexpr int tile = kTileDim;
    const bool multiBand = ( metric == ChangeMetric::Cva || metric == ChangeMetric::Mad );
    const int bandCount = multiBand ? beforeDs.bandCount() : 1;
    constexpr int kMaxStreamingBands = 4096;
    if ( multiBand && bandCount > kMaxStreamingBands )
    {
        throw RSOperatorError(
            ErrorCode::InvalidInputData,
            "multi-band change streaming supports up to " + std::to_string( kMaxStreamingBands )
                + " bands, got " + std::to_string( bandCount ) );
    }
    if ( opts.makeMask && opts.commitSpec )
    {
        throw RSOperatorError(
            ErrorCode::InvalidParameter,
            "makeMask cannot be combined with a magnitude-output commitSpec: the final "
            "deliverable is the derived mask, not the intermediate magnitude raster" );
    }

    // 1-based band lists for readTileBip: multi-band metrics interleave all
    // bands; single-band metrics only the configured before/after pair.
    std::vector<int> beforeBands, afterBands;
    beforeBands.reserve( static_cast<size_t>( bandCount ) );
    afterBands.reserve( static_cast<size_t>( bandCount ) );
    for ( int b = 0; b < bandCount; ++b )
    {
        beforeBands.push_back( multiBand ? b + 1 : opts.beforeBand );
        afterBands.push_back( multiBand ? b + 1 : opts.afterBand );
    }

    const size_t maxTilePixels = static_cast<size_t>( tile ) * tile;
    const size_t B = static_cast<size_t>( bandCount );
    std::vector<float> beforeBip( maxTilePixels * B );
    std::vector<float> afterBip( maxTilePixels * B );
    std::vector<float> bandScratch( maxTilePixels );
    const float nan = std::numeric_limits<float>::quiet_NaN();

    const size_t pixelCount = static_cast<size_t>( width ) * height;
    if ( opts.makeMask && pixelCount > static_cast<size_t>( std::numeric_limits<std::int32_t>::max() ) )
    {
        throw RSOperatorError(
            ErrorCode::InvalidParameter,
            "mask path requires a full-resolution mask; raster too large "
            "(would exceed 2^31 pixels)" );
    }

    // Tile iteration shared by the read-only passes.
    auto forEachTile = [&]( const auto &fn ) {
        for ( int y = 0; y < height; y += tile )
        {
            const int h = std::min( tile, height - y );
            for ( int x = 0; x < width; x += tile )
            {
                const int w = std::min( tile, width - x );
                context.throwIfCancelled();
                if ( !readTileBip( beforeDs, afterDs, beforeBands, afterBands,
                                   x, y, w, h, beforeBip, afterBip, bandScratch ) )
                {
                    throw RSOperatorError( ErrorCode::GdalError,
                                           "Failed to read input tile at (" +
                                               std::to_string( x ) + ", " + std::to_string( y ) + ")" );
                }
                fn( x, y, w, h, static_cast<size_t>( w ) * h );
            }
        }
    };

    QString calcError;

    // --- MAD passes 1 & 2: covariance accumulation -------------------------
    ChangeDetection::MadStreamingState madState;
    if ( metric == ChangeMetric::Mad )
    {
        forEachTile( [&]( int, int, int, int, size_t n ) {
            if ( !ChangeDetection::madAccumulateSums( beforeBip.data(), afterBip.data(),
                                                      n, bandCount, &madState ) )
            {
                throw RSOperatorError( ErrorCode::ComputationError,
                                       "MAD sum accumulation failed" );
            }
        } );
        if ( !ChangeDetection::madFinalizeMeans( &madState, &calcError ) )
        {
            throw RSOperatorError( ErrorCode::ComputationError,
                                   "MAD computation failed: " + calcError.toStdString() );
        }
        context.reportProgress( 0.5, "Computing MAD statistics" );

        forEachTile( [&]( int, int, int, int, size_t n ) {
            if ( !ChangeDetection::madAccumulateCentered( beforeBip.data(), afterBip.data(),
                                                          n, bandCount, &madState ) )
            {
                throw RSOperatorError( ErrorCode::ComputationError,
                                       "MAD covariance accumulation failed" );
            }
        } );
        if ( !ChangeDetection::madFinalize( &madState, &calcError ) )
        {
            throw RSOperatorError( ErrorCode::ComputationError,
                                   "MAD computation failed: " + calcError.toStdString() );
        }
        context.reportProgress( 0.6, "MAD coefficients ready" );
    }

    // --- Magnitude write pass ----------------------------------------------
    const std::string magPath = opts.makeMask ? context.tempPath( ".tif" ) : opts.outputPath;
    const std::string writeTarget = opts.commitSpec ? opts.commitSpec->tempPath.toStdString() : magPath;

    sicnu::runtime::chunk::TileRunPartition partition;
    partition.rasterWidth = width;
    partition.rasterHeight = height;
    partition.tileWidth = tile;
    partition.tileHeight = tile;
    partition.halo = 0;
    partition.bands = 1;

    Json::Value canonParams = opts.canonicalParams;
    if ( canonParams.empty() )
    {
        const char *bDesc = beforeDs.dataset() ? GDALGetDescription( reinterpret_cast<GDALDatasetH>( beforeDs.dataset() ) ) : "";
        const char *aDesc = afterDs.dataset() ? GDALGetDescription( reinterpret_cast<GDALDatasetH>( afterDs.dataset() ) ) : "";
        canonParams["before"] = bDesc ? bDesc : "";
        canonParams["after"] = aDesc ? aDesc : "";
        canonParams["output"] = opts.outputPath;
        canonParams["method"] = opts.methodLabel;
        canonParams["beforeBand"] = opts.beforeBand;
        canonParams["afterBand"] = opts.afterBand;
        canonParams["width"] = width;
        canonParams["height"] = height;
        canonParams["bands"] = bandCount;
        canonParams["kernelVersion"] = 1;
        // Mask-derivation parameters belong to the run identity for the same
        // reason as in rs:change_detection (R1 P1-2): a cache hit must never
        // serve a mask derived under different threshold/cleanup parameters.
        if ( opts.makeMask )
        {
            canonParams["threshold"] = opts.threshold;
            canonParams["thresholdMethod"] = opts.thresholdMethod;
            canonParams["percentile"] = opts.percentile;
            canonParams["statisticalK"] = opts.statisticalK;
            canonParams["minAreaPixels"] = opts.minAreaPixels;
            canonParams["cleanup"] = opts.cleanup;
            canonParams["cleanupIterations"] = opts.cleanupIterations;
        }
    }

    const std::string opId = opts.operatorId.empty()
                                 ? ( "rs:change_" + opts.methodLabel )
                                 : opts.operatorId;

    GDALDatasetH outDs = nullptr;
    GDALRasterBandH outBand = nullptr;

    auto ensureOutDs = [&]() {
        if ( !outDs )
        {
            QString outErr;
            outDs = createOutputTiff( QString::fromStdString( writeTarget ), width, height,
                                      1, static_cast<int>( GDT_Float32 ),
                                      beforeDs.geoTransform(), beforeDs.projection(), &outErr );
            if ( !outDs )
            {
                throw RSOperatorError( ErrorCode::FileNotWritable,
                                       "Failed to create change magnitude raster: " +
                                           outErr.toStdString() );
            }
            outBand = GDALGetRasterBand( outDs, 1 );
            if ( outBand )
                GDALSetRasterNoDataValue( outBand, std::numeric_limits<double>::quiet_NaN() );
        }
    };

    StreamingMagnitudeStats magStats;
    context.reportProgress( ( metric == ChangeMetric::Mad ) ? 0.7 : 0.5,
                            "Computing " + opts.methodLabel + " magnitude" );

    // Both execution modes call the compute kernel serially; only its owned
    // output travels to the sink. Reuse the input tiles across all passes.
    const bool serial = opts.executionMode == ChunkedRunOptions::Mode::Resumable;
    std::shared_ptr<std::vector<float>> previousOutput;
    sicnu::operators::ChunkTileKernel kernel = [&]( const sicnu::runtime::chunk::TileSpec &s ) -> std::vector<float> {
        const int w = s.width;
        const int h = s.height;
        const size_t n = static_cast<size_t>( w ) * h;
        std::vector<float> tOut;
        // The sequential sink has finished consuming the preceding tile.
        // Only reuse its storage after the runner releases its last reference.
        if ( serial && previousOutput.use_count() == 1 )
            tOut.swap( *previousOutput );
        tOut.resize( s.bufferElementCount() );

        if ( !readTileBip( beforeDs, afterDs, beforeBands, afterBands,
                           s.xOffset, s.yOffset, w, h, beforeBip, afterBip, bandScratch ) )
        {
            throw RSOperatorError( ErrorCode::GdalError,
                                   "Failed to read input tile at (" +
                                       std::to_string( s.xOffset ) + ", " + std::to_string( s.yOffset ) + ")" );
        }

        switch ( metric )
        {
            case ChangeMetric::Mad:
                ChangeDetection::madTransformTile( beforeBip.data(), afterBip.data(),
                                                   n, bandCount, madState, tOut.data() );
                break;
            case ChangeMetric::Cva:
            {
                if ( !ChangeDetection::cvaMagnitudeBip( beforeBip.data(), afterBip.data(),
                                                        bandCount, n, tOut.data() ) )
                {
                    throw RSOperatorError( ErrorCode::ComputationError,
                                           "CVA magnitude failed on tile" );
                }
                break;
            }
            case ChangeMetric::Difference:
                for ( size_t p = 0; p < n; ++p )
                {
                    const float d = afterBip[p] - beforeBip[p];
                    tOut[p] = std::isnan( d ) ? nan : d;
                }
                break;
            case ChangeMetric::AbsoluteDifference:
                for ( size_t p = 0; p < n; ++p )
                {
                    const float d = afterBip[p] - beforeBip[p];
                    tOut[p] = std::isnan( d ) ? nan : std::fabs( d );
                }
                break;
            case ChangeMetric::NormalizedDifference:
                for ( size_t p = 0; p < n; ++p )
                {
                    tOut[p] = MathUtils::safeDiv( afterBip[p] - beforeBip[p],
                                                  afterBip[p] + beforeBip[p] );
                }
                break;
            case ChangeMetric::Ratio:
                for ( size_t p = 0; p < n; ++p )
                {
                    tOut[p] = ( beforeBip[p] <= 0.0f )
                                   ? nan
                                   : afterBip[p] / beforeBip[p];
                }
                break;
        }
        return tOut;
    };

    auto sink = [&]( const sicnu::runtime::chunk::TilePayload &p ) {
        ensureOutDs();
        const int x = p.spec.xOffset;
        const int y = p.spec.yOffset;
        const int w = p.spec.width;
        const int h = p.spec.height;
        const size_t n = static_cast<size_t>( w ) * h;

        if ( outBand && GDALRasterIO( outBand, GF_Write, x, y, w, h, p.pixels->data(),
                                      w, h, GDT_Float32, 0, 0 ) != CE_None )
        {
            throw RSOperatorError( ErrorCode::FileNotWritable,
                                   "Failed to write change magnitude tile at (" +
                                       std::to_string( x ) + ", " + std::to_string( y ) + ")" );
        }
        for ( size_t i = 0; i < n; ++i )
            magStats.add( ( *p.pixels )[i] );
        if ( serial )
            previousOutput = p.pixels;
    };

    sicnu::operators::ChunkedRunOptions chunkOpts;
    chunkOpts.mode = opts.executionMode;
    chunkOpts.commitSpec = opts.commitSpec;
    chunkOpts.cleanupScratchOnSuccess = true;
    if ( !opts.resumeStateBase.empty() )
        chunkOpts.resumeStateBase = opts.resumeStateBase;
    if ( !opts.scratchRoot.empty() )
        chunkOpts.scratchRoot = opts.scratchRoot;

    // #2104 (R33-T04 WP09): the journal's PUBLISHED marker is written by the
    // magnitude phase, but a mask run's FINAL deliverable is the MASK at
    // outputPath. When the mask write failed or was cancelled after the
    // magnitude publish (its temp is removed either way), the marker must
    // NOT speak for the run — the marker hit would then demand manual
    // journal surgery. Bind the claim to the final deliverable: a marker
    // whose output is not a verifiably-completed product of THIS
    // parameterization demotes to a rebuild (magnitude tiles are reused per
    // the resume contract, the mask is re-derived and re-published).
    {
        const std::string outputPath = opts.outputPath;
        const std::string methodLabel = opts.methodLabel;
        const bool makeMask = opts.makeMask;
        const std::string identity = changeRunIdentityDigest( canonParams );
        chunkOpts.verifyPublishedOutput =
            [outputPath, methodLabel, makeMask, identity]( std::string &reason ) {
            GdalDatasetWrapper probe;
            if ( !probe.open( QString::fromStdString( outputPath ) ) || !probe.dataset() )
            {
                reason = "published output is missing or unreadable: " + outputPath;
                return false;
            }
            auto dsH = reinterpret_cast<GDALDatasetH>( probe.dataset() );
            const char *stamp =
                GDALGetMetadataItem( dsH, "SICNU_CHANGE_IDENTITY", nullptr );
            if ( !stamp || !*stamp || identity != std::string( stamp ) )
            {
                reason = "published output was last written by a different "
                         "parameterization: "
                    + outputPath;
                return false;
            }
            if ( makeMask )
            {
                // Mask-phase evidence: only a COMPLETED mask carries the
                // method + threshold/counts stamp (a magnitude raster or a
                // partial mask does not).
                const char *method =
                    GDALGetMetadataItem( dsH, "SICNU_CHANGE_METHOD", nullptr );
                const char *threshold =
                    GDALGetMetadataItem( dsH, "SICNU_CHANGE_THRESHOLD", nullptr );
                if ( ( method && std::string( method ) == methodLabel && threshold ) )
                    return true;
                reason = "published magnitude never completed its mask phase: "
                    + outputPath;
                return false;
            }
            return true;
        };
    }

    chunkOpts.publish = [&]() {
        if ( outDs )
        {
            GDALSetMetadataItem( outDs, "SICNU_CHANGE_METHOD", opts.methodLabel.c_str(), nullptr );
            GDALSetMetadataItem( outDs, "SICNU_CHANGE_IDENTITY",
                                 changeRunIdentityDigest( canonParams ).c_str(), nullptr );
            GDALSetMetadataItem( outDs, "SICNU_CHANGE_MEAN",
                                 QString::number( magStats.mean, 'g', 17 ).toUtf8().constData(), nullptr );
            GDALSetMetadataItem( outDs, "SICNU_CHANGE_STDDEV",
                                 QString::number( magStats.stddev(), 'g', 17 ).toUtf8().constData(), nullptr );
            GDALSetMetadataItem( outDs, "SICNU_CHANGE_MIN",
                                 QString::number( magStats.minVal, 'g', 17 ).toUtf8().constData(), nullptr );
            GDALSetMetadataItem( outDs, "SICNU_CHANGE_MAX",
                                 QString::number( magStats.maxVal, 'g', 17 ).toUtf8().constData(), nullptr );
            if ( GDALClose( outDs ) != CE_None )
            {
                outDs = nullptr;
                throw RSOperatorError( ErrorCode::FileNotWritable,
                                       "Failed to finalize change output (flush failed): " +
                                           opts.outputPath );
            }
            outDs = nullptr;
        }
    };

    struct OutDsGuard
    {
        GDALDatasetH &ds;
        const std::string &path;
        bool committed = false;
        ~OutDsGuard()
        {
            if ( ds )
            {
                GDALClose( ds );
                ds = nullptr;
            }
            if ( !committed && !path.empty() )
            {
                QFile::remove( QString::fromStdString( path ) );
            }
        }
    } outGuard{ outDs, writeTarget, false };

    sicnu::operators::ChunkedRunResult chunkRes = sicnu::operators::runChunkedOperator(
        opId, canonParams, context, partition,
        sicnu::runtime::chunk::TileRunDeterminism::BitExact,
        kernel, sink, chunkOpts );

    outGuard.committed = true;

    if ( chunkRes.alreadyPublished )
    {
        if ( outDs )
        {
            GDALClose( outDs );
            outDs = nullptr;
        }
        GdalDatasetWrapper pubDs;
        if ( !pubDs.open( QString::fromStdString( opts.outputPath ) ) || !pubDs.dataset() )
        {
            // Non-mask path: the magnitude raster IS the output, so a
            // missing artifact would fall through to the success return
            // below with fabricated telemetry and a non-existent output
            // path. The mask path's own block below raises its typed error.
            if ( !opts.makeMask )
            {
                throw RSOperatorError(
                    ErrorCode::GdalError,
                    "Execution cache reports this change run as already published, but the "
                    "output cannot be reopened: "
                        + opts.outputPath
                        + " — delete the chunk journal for this run (under "
                        + context.workDir() + "/chunked-*), or pick a different output path" );
            }
        }
        else
        {
            auto dsH = reinterpret_cast<GDALDatasetH>( pubDs.dataset() );
            // Identity verification (R28-T01): several parameterizations can
            // share one output path and the last writer wins on disk — this
            // journal hit must not serve another parameterization's stats as
            // this run's result.
            const char *identity =
                GDALGetMetadataItem( dsH, "SICNU_CHANGE_IDENTITY", nullptr );
            const char *m = GDALGetMetadataItem( dsH, "SICNU_CHANGE_MEAN", nullptr );
            const char *s = GDALGetMetadataItem( dsH, "SICNU_CHANGE_STDDEV", nullptr );
            const char *mn = GDALGetMetadataItem( dsH, "SICNU_CHANGE_MIN", nullptr );
            const char *mx = GDALGetMetadataItem( dsH, "SICNU_CHANGE_MAX", nullptr );
            // A product carrying the R28 stat record is by construction not a
            // pre-R28 product, so the identity stamp must be present too —
            // accepting a digest-less record would silently serve another
            // parameterization's stats (the exact R1 P1-2 failure).
            if ( m && s && mn && mx && ( !identity || !*identity ) )
            {
                throw RSOperatorError(
                    ErrorCode::InvalidInputData,
                    "Published change output at " + opts.outputPath
                        + " carries a stat record but no SICNU_CHANGE_IDENTITY stamp; its "
                          "parameters cannot be verified against this run. Delete the output "
                          "and the chunk journal for this run, or pick a different output "
                          "path." );
            }
            if ( identity && *identity
                 && changeRunIdentityDigest( canonParams ) != std::string( identity ) )
            {
                throw RSOperatorError(
                    ErrorCode::InvalidInputData,
                    "Execution cache reports this change run as already published, but the "
                    "output at "
                        + opts.outputPath
                        + " was last written by a DIFFERENT parameterization of the operator "
                          "(SICNU_CHANGE_IDENTITY mismatch — e.g. another threshold or method "
                          "ran to the same output path). Delete the output and the chunk "
                          "journal for this run, or pick a different output path." );
            }
            // Mask runs read these from the published MASK, which this
            // revision always stamps — a mask missing any of them is not a
            // product of a completed run, and silently defaulting the stats
            // to zero would fabricate a plausible-looking result JSON.
            if ( opts.makeMask && ( !m || !s || !mn || !mx ) )
            {
                throw RSOperatorError(
                    ErrorCode::InvalidInputData,
                    "Published change mask at " + opts.outputPath
                        + " is missing its SICNU_CHANGE_{MEAN,STDDEV,MIN,MAX} stat record "
                          "(written by every completed run of this version). It was likely "
                          "produced by an older build or modified; delete it and the chunk "
                          "journal for this run, or pick a different output path." );
            }
            if ( m ) magStats.mean = parsePublishedStat( m, "SICNU_CHANGE_MEAN", opts.outputPath );
            if ( s )
            {
                const double sd = parsePublishedStat( s, "SICNU_CHANGE_STDDEV", opts.outputPath );
                magStats.validCount = ( sd > 0.0 ) ? 2 : 1;
                // Welford invariant: variance() = m2 / validCount, so m2 = sd² × validCount
                magStats.m2 = sd * sd * static_cast<double>( magStats.validCount );
            }
            if ( mn ) magStats.minVal = parsePublishedStat( mn, "SICNU_CHANGE_MIN", opts.outputPath );
            if ( mx ) magStats.maxVal = parsePublishedStat( mx, "SICNU_CHANGE_MAX", opts.outputPath );
        }
    }

    // --- Non-mask path: the magnitude raster is the output. ----------------
    if ( !opts.makeMask )
    {
        Json::Value result( Json::objectValue );
        result["output"] = opts.outputPath;
        result["method"] = opts.methodLabel;
        result["mean"] = magStats.mean;
        result["stddev"] = magStats.stddev();
        result["variance"] = magStats.variance();
        result["min"] = magStats.minVal;
        result["max"] = magStats.maxVal;
        result["total_tiles"] = static_cast<Json::UInt64>( chunkRes.totalTiles );
        result["tiles_computed"] = static_cast<Json::UInt64>( chunkRes.tilesComputed );
        result["tiles_reused"] = static_cast<Json::UInt64>( chunkRes.tilesReused );
        result["already_published"] = chunkRes.alreadyPublished;
        if ( !chunkRes.publishedAssetId.isEmpty() )
        {
            result["published_asset_id"] = chunkRes.publishedAssetId.toStdString();
        }
        context.reportProgress( 1.0, "Change detection complete" );
        return result;
    }

    // --- Mask path: threshold from the streaming stats, then the mask. -----
    context.reportProgress( 0.8, "Computing change threshold" );
    MaskDerivation derived;
    if ( chunkRes.alreadyPublished )
    {
        // Execution-cache hit: the journal's publish marker covers the
        // magnitude phase only, so this run never wrote (and the first run
        // already deleted) the magnitude temp — re-deriving the mask from it
        // would reopen a file that does not exist. The published MASK is the
        // durable record of the completed run: verify its identity and read
        // the persisted threshold/counts back instead.
        GdalDatasetWrapper pubMaskDs;
        if ( !pubMaskDs.open( QString::fromStdString( opts.outputPath ) ) )
        {
            throw RSOperatorError(
                ErrorCode::GdalError,
                "Execution cache reports this change run as already published, but the "
                "change mask output cannot be reopened: "
                    + opts.outputPath
                    + " — delete the output and the chunk journal for this run (under "
                    + context.workDir() + "/chunked-*), or pick a different output path" );
        }
        auto maskH = reinterpret_cast<GDALDatasetH>( pubMaskDs.dataset() );
        const char *method = GDALGetMetadataItem( maskH, "SICNU_CHANGE_METHOD", nullptr );
        if ( !method || opts.methodLabel != method )
        {
            throw RSOperatorError(
                ErrorCode::InvalidInputData,
                "Published change mask at " + opts.outputPath + " was produced by method '"
                    + ( method ? method : "<none>" ) + "', not '" + opts.methodLabel
                    + "' — the output no longer matches this run; delete it or pick a "
                      "different output path" );
        }
        derived.thresholdUsed = static_cast<float>( parsePublishedStat(
            GDALGetMetadataItem( maskH, "SICNU_CHANGE_THRESHOLD", nullptr ),
            "SICNU_CHANGE_THRESHOLD", opts.outputPath ) );
        derived.changed = parsePublishedCount(
            GDALGetMetadataItem( maskH, "SICNU_CHANGE_CHANGED", nullptr ),
            "SICNU_CHANGE_CHANGED", opts.outputPath );
        derived.evaluated = parsePublishedCount(
            GDALGetMetadataItem( maskH, "SICNU_CHANGE_EVALUATED", nullptr ),
            "SICNU_CHANGE_EVALUATED", opts.outputPath );
    }
    else
    {
        try
        {
            derived = writeMaskFromMagnitude( magPath, beforeDs, width, height, opts, magStats, context,
                                          canonParams );
            QFile::remove( QString::fromStdString( magPath ) );
        }
        catch ( ... )
        {
            QFile::remove( QString::fromStdString( magPath ) );
            throw;
        }
    }

    Json::Value result( Json::objectValue );
    result["output"] = opts.outputPath;
    result["method"] = opts.methodLabel;
    result["thresholdUsed"] = derived.thresholdUsed;
    result["changedPixels"] = static_cast<Json::UInt64>( derived.changed );
    result["totalPixels"] = static_cast<Json::UInt64>( derived.evaluated );
    result["changedPercent"] = derived.evaluated == 0
        ? 0.0
        : 100.0 * static_cast<double>( derived.changed ) / static_cast<double>( derived.evaluated );
    result["mean"] = static_cast<float>( magStats.mean );
    result["stddev"] = static_cast<float>( magStats.stddev() );
    // Parity with the magnitude-path result: cache-hit runs are visible as
    // such (values above come from the persisted record in that case).
    result["already_published"] = chunkRes.alreadyPublished;
    if ( beforeDs.hasGeoTransform() )
    {
        const auto gt = beforeDs.geoTransform();
        const double det = std::abs( gt[1] * gt[5] - gt[2] * gt[4] );
        double pixelArea = det;
        // Geographic CRS: |det(gt)| counts square DEGREES, not m². Convert
        // with scene-centre arc lengths (Snyder) so changedArea is always m²,
        // matching the projected-CRS unit (#700, #2940).
        if ( pixelArea > 0.0 && isGeographicCrs( beforeDs.projection() ) )
        {
            const double phiDeg = MathUtils::sceneCentreLatitudeDeg( gt, height );
            const auto arc = MathUtils::wgs84ArcAtLatitudeDeg( phiDeg );
            pixelArea = det * arc.perDegLon * arc.perDegLat;
        }
        else if ( pixelArea > 0.0 )
        {
            // Projected CRS with a non-metre linear unit (US survey foot,
            // etc.): |gt|·|gt| counts square CRS units, not m² — scaling by
            // the linear unit squared keeps the "always m2" contract of the
            // schema and of the geographic branch above (R26-S10).
            OGRSpatialReferenceH srs = OSRNewSpatialReference( nullptr );
            if ( srs != nullptr )
            {
                if ( OSRSetFromUserInput( srs, beforeDs.projection().toUtf8().constData() ) == OGRERR_NONE
                     && OSRIsProjected( srs ) )
                {
                    const double metresPerUnit = OSRGetLinearUnits( srs, nullptr );
                    if ( metresPerUnit > 0.0 && std::abs( metresPerUnit - 1.0 ) > 1e-9 )
                        pixelArea *= metresPerUnit * metresPerUnit;
                }
                OSRDestroySpatialReference( srs );
            }
        }
        if ( pixelArea > 0.0 )
        {
            result["changedArea"] = static_cast<double>( derived.changed ) * pixelArea;
            result["changedAreaUnit"] = "m2";
        }
    }
    context.reportProgress( 1.0, "Change detection complete" );
    return result;
}

// ---------------------------------------------------------------------------
// Streaming change atoms: rs:change_log_ratio / rs:change_cva_angle /
// rs:change_sam / rs:change_irmad. All four reuse readTileBip (masked 256x256
// BIP tile reads), StreamingMagnitudeStats and the guard-protected streamed
// GeoTIFF output; no full input or output frame is materialized (the one
// documented exception is IR-MAD's per-pixel weight frame, see the header).
// ---------------------------------------------------------------------------

Json::Value runLogRatioStreaming( const GdalDatasetWrapper &beforeDs,
                                  const GdalDatasetWrapper &afterDs,
                                  int width, int height,
                                  const ChangeAtomStreamingOptions &opts,
                                  RSOperatorContext &context )
{
    constexpr int tile = kTileDim;
    const size_t maxTilePixels = static_cast<size_t>( tile ) * tile;
    std::vector<float> beforeBip( maxTilePixels ), afterBip( maxTilePixels );
    std::vector<float> bandScratch( maxTilePixels ), tileOut( maxTilePixels );
    const float nan = std::numeric_limits<float>::quiet_NaN();
    // Matches ChangeDetection::logRatio's epsilon handling.
    const float epsilon = ( opts.epsilon > 0.0f ) ? opts.epsilon : 1e-4f;
    const std::vector<int> beforeBands{ opts.beforeBand };
    const std::vector<int> afterBands{ opts.afterBand };

    QString outErr;
    GDALDatasetH outDs = createOutputTiff( QString::fromStdString( opts.outputPath ), width, height,
                                           1, static_cast<int>( GDT_Float32 ),
                                           beforeDs.geoTransform(), beforeDs.projection(), &outErr );
    if ( !outDs )
    {
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "Failed to create log-ratio output raster: " +
                                   outErr.toStdString() );
    }
    DatasetFileGuard outGuard{ outDs, opts.outputPath, false };
    GDALRasterBandH outBand = GDALGetRasterBand( outDs, 1 );
    if ( outBand )
        GDALSetRasterNoDataValue( outBand, std::numeric_limits<double>::quiet_NaN() );

    StreamingMagnitudeStats stats;
    context.reportProgress( 0.5, "Computing log-ratio change" );
    for ( int y = 0; y < height; y += tile )
    {
        const int h = std::min( tile, height - y );
        for ( int x = 0; x < width; x += tile )
        {
            const int w = std::min( tile, width - x );
            const size_t n = static_cast<size_t>( w ) * h;
            context.throwIfCancelled();
            if ( !readTileBip( beforeDs, afterDs, beforeBands, afterBands,
                               x, y, w, h, beforeBip, afterBip, bandScratch ) )
            {
                throw RSOperatorError( ErrorCode::GdalError,
                                       "Failed to read input tile at (" +
                                           std::to_string( x ) + ", " + std::to_string( y ) + ")" );
            }
            // ChangeDetection::logRatio, per tile.
            for ( size_t p = 0; p < n; ++p )
            {
                const float b = beforeBip[p];
                const float a = afterBip[p];
                if ( !std::isfinite( b ) || !std::isfinite( a ) )
                {
                    tileOut[p] = nan;
                    continue;
                }
                const double valBefore =
                    std::max( static_cast<double>( b ), 0.0 ) + static_cast<double>( epsilon );
                const double valAfter =
                    std::max( static_cast<double>( a ), 0.0 ) + static_cast<double>( epsilon );
                tileOut[p] = static_cast<float>( std::log( valAfter ) - std::log( valBefore ) );
            }
            if ( GDALRasterIO( outBand, GF_Write, x, y, w, h, tileOut.data(),
                               w, h, GDT_Float32, 0, 0 ) != CE_None )
            {
                throw RSOperatorError( ErrorCode::FileNotWritable,
                                       "Failed to write log-ratio tile at (" +
                                           std::to_string( x ) + ", " + std::to_string( y ) + ")" );
            }
            for ( size_t p = 0; p < n; ++p )
                stats.add( tileOut[p] );
        }
    }
    if ( GDALClose( outDs ) != CE_None )
    {
        outDs = nullptr; // guard still owns the path; it removes the partial output
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "Failed to finalize log-ratio output (flush failed): " +
                                   opts.outputPath );
    }
    outGuard.ds = nullptr;
    outGuard.committed = true;

    context.reportProgress( 1.0, "Log-ratio change complete" );
    Json::Value result( Json::objectValue );
    result["output"] = opts.outputPath;
    result["method"] = "log_ratio";
    result["width"] = width;
    result["height"] = height;
    result["mean"] = static_cast<float>( stats.mean );
    result["stddev"] = static_cast<float>( stats.stddev() );
    return result;
}

Json::Value runCvaAngleStreaming( const GdalDatasetWrapper &beforeDs,
                                  const GdalDatasetWrapper &afterDs,
                                  int width, int height,
                                  const ChangeAtomStreamingOptions &opts,
                                  RSOperatorContext &context )
{
    constexpr int tile = kTileDim;
    const size_t maxTilePixels = static_cast<size_t>( tile ) * tile;
    std::vector<float> beforeBip( maxTilePixels * 2 ), afterBip( maxTilePixels * 2 );
    std::vector<float> bandScratch( maxTilePixels );
    std::vector<float> b1( maxTilePixels ), b2( maxTilePixels );
    std::vector<float> a1( maxTilePixels ), a2( maxTilePixels );
    std::vector<float> magBuf( maxTilePixels ), tileOut( maxTilePixels );
    std::vector<uint8_t> quadBuf( maxTilePixels );
    const std::vector<int> beforeBands{ opts.beforeBand, opts.beforeBand2 };
    const std::vector<int> afterBands{ opts.afterBand, opts.afterBand2 };
    const bool quadrant = ( opts.mode == "quadrant" );

    QString outErr;
    GDALDatasetH outDs = createOutputTiff( QString::fromStdString( opts.outputPath ), width, height,
                                           1, static_cast<int>( GDT_Float32 ),
                                           beforeDs.geoTransform(), beforeDs.projection(), &outErr );
    if ( !outDs )
    {
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "Failed to create CVA angle output raster: " +
                                   outErr.toStdString() );
    }
    DatasetFileGuard outGuard{ outDs, opts.outputPath, false };
    GDALRasterBandH outBand = GDALGetRasterBand( outDs, 1 );
    if ( outBand )
    {
        // Quadrant mode declares 255 as NoData (invalid pixels carry 255, like
        // the full-frame path); angle mode declares NaN.
        GDALSetRasterNoDataValue( outBand, quadrant ? 255.0
                                                    : std::numeric_limits<double>::quiet_NaN() );
    }

    context.reportProgress( 0.5, "Computing CVA angle" );
    for ( int y = 0; y < height; y += tile )
    {
        const int h = std::min( tile, height - y );
        for ( int x = 0; x < width; x += tile )
        {
            const int w = std::min( tile, width - x );
            const size_t n = static_cast<size_t>( w ) * h;
            context.throwIfCancelled();
            if ( !readTileBip( beforeDs, afterDs, beforeBands, afterBands,
                               x, y, w, h, beforeBip, afterBip, bandScratch ) )
            {
                throw RSOperatorError( ErrorCode::GdalError,
                                       "Failed to read input tile at (" +
                                           std::to_string( x ) + ", " + std::to_string( y ) + ")" );
            }
            // De-interleave the 2-band BIP tile into the band-major buffers
            // the full-frame kernels expect.
            for ( size_t p = 0; p < n; ++p )
            {
                b1[p] = beforeBip[p * 2];
                b2[p] = beforeBip[p * 2 + 1];
                a1[p] = afterBip[p * 2];
                a2[p] = afterBip[p * 2 + 1];
            }
            QString err;
            if ( quadrant )
            {
                if ( !ChangeDetection::cvaQuadrant( b1.data(), b2.data(), a1.data(), a2.data(),
                                                    n, quadBuf.data(), &err ) )
                {
                    throw RSOperatorError( ErrorCode::ComputationError,
                                           "CVA quadrant calculation failed: " + err.toStdString() );
                }
                for ( size_t p = 0; p < n; ++p )
                    tileOut[p] = static_cast<float>( quadBuf[p] );
            }
            else
            {
                // The magnitude is a per-tile scratch byproduct; only the
                // angle is written.
                if ( !ChangeDetection::cvaMagnitudeAndAngle( b1.data(), b2.data(), a1.data(), a2.data(),
                                                             n, magBuf.data(), tileOut.data(), &err ) )
                {
                    throw RSOperatorError( ErrorCode::ComputationError,
                                           "CVA angle calculation failed: " + err.toStdString() );
                }
            }
            if ( GDALRasterIO( outBand, GF_Write, x, y, w, h, tileOut.data(),
                               w, h, GDT_Float32, 0, 0 ) != CE_None )
            {
                throw RSOperatorError( ErrorCode::FileNotWritable,
                                       "Failed to write CVA angle tile at (" +
                                           std::to_string( x ) + ", " + std::to_string( y ) + ")" );
            }
        }
    }
    if ( GDALClose( outDs ) != CE_None )
    {
        outDs = nullptr;
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "Failed to finalize CVA-angle output (flush failed): " +
                                   opts.outputPath );
    }
    outGuard.ds = nullptr;
    outGuard.committed = true;

    context.reportProgress( 1.0, "CVA angle complete" );
    Json::Value result( Json::objectValue );
    result["output"] = opts.outputPath;
    result["method"] = "cva_angle";
    result["mode"] = opts.mode;
    result["width"] = width;
    result["height"] = height;
    return result;
}

Json::Value runSamStreaming( const GdalDatasetWrapper &beforeDs,
                             const GdalDatasetWrapper &afterDs,
                             int width, int height,
                             const ChangeAtomStreamingOptions &opts,
                             RSOperatorContext &context )
{
    constexpr int tile = kTileDim;
    const int bandCount = beforeDs.bandCount();
    const size_t B = static_cast<size_t>( bandCount );
    const size_t maxTilePixels = static_cast<size_t>( tile ) * tile;
    std::vector<float> beforeBip( maxTilePixels * B ), afterBip( maxTilePixels * B );
    std::vector<float> bandScratch( maxTilePixels ), tileOut( maxTilePixels );
    // Per-tile band-major buffers + pointers for ChangeDetection::samChangeAngle.
    std::vector<std::vector<float>> beforeBandBufs( B ), afterBandBufs( B );
    for ( size_t b = 0; b < B; ++b )
    {
        beforeBandBufs[b].resize( maxTilePixels );
        afterBandBufs[b].resize( maxTilePixels );
    }
    std::vector<const float *> bPtrs( B ), aPtrs( B );
    std::vector<int> beforeBands, afterBands;
    beforeBands.reserve( B );
    afterBands.reserve( B );
    for ( size_t b = 0; b < B; ++b )
    {
        beforeBands.push_back( static_cast<int>( b ) + 1 );
        afterBands.push_back( static_cast<int>( b ) + 1 );
    }

    QString outErr;
    GDALDatasetH outDs = createOutputTiff( QString::fromStdString( opts.outputPath ), width, height,
                                           1, static_cast<int>( GDT_Float32 ),
                                           beforeDs.geoTransform(), beforeDs.projection(), &outErr );
    if ( !outDs )
    {
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "Failed to create SAM output raster: " +
                                   outErr.toStdString() );
    }
    DatasetFileGuard outGuard{ outDs, opts.outputPath, false };
    GDALRasterBandH outBand = GDALGetRasterBand( outDs, 1 );
    if ( outBand )
        GDALSetRasterNoDataValue( outBand, std::numeric_limits<double>::quiet_NaN() );

    StreamingMagnitudeStats stats;
    context.reportProgress( 0.5, "Computing SAM change" );
    for ( int y = 0; y < height; y += tile )
    {
        const int h = std::min( tile, height - y );
        for ( int x = 0; x < width; x += tile )
        {
            const int w = std::min( tile, width - x );
            const size_t n = static_cast<size_t>( w ) * h;
            context.throwIfCancelled();
            if ( !readTileBip( beforeDs, afterDs, beforeBands, afterBands,
                               x, y, w, h, beforeBip, afterBip, bandScratch ) )
            {
                throw RSOperatorError( ErrorCode::GdalError,
                                       "Failed to read input tile at (" +
                                           std::to_string( x ) + ", " + std::to_string( y ) + ")" );
            }
            for ( size_t b = 0; b < B; ++b )
            {
                bPtrs[b] = beforeBandBufs[b].data();
                aPtrs[b] = afterBandBufs[b].data();
            }
            for ( size_t p = 0; p < n; ++p )
            {
                for ( size_t b = 0; b < B; ++b )
                {
                    beforeBandBufs[b][p] = beforeBip[p * B + b];
                    afterBandBufs[b][p] = afterBip[p * B + b];
                }
            }
            QString err;
            if ( !ChangeDetection::samChangeAngle( bPtrs.data(), aPtrs.data(), bandCount,
                                                   n, tileOut.data(), &err ) )
            {
                throw RSOperatorError( ErrorCode::ComputationError,
                                       "SAM computation failed: " + err.toStdString() );
            }
            if ( GDALRasterIO( outBand, GF_Write, x, y, w, h, tileOut.data(),
                               w, h, GDT_Float32, 0, 0 ) != CE_None )
            {
                throw RSOperatorError( ErrorCode::FileNotWritable,
                                       "Failed to write SAM tile at (" +
                                           std::to_string( x ) + ", " + std::to_string( y ) + ")" );
            }
            for ( size_t p = 0; p < n; ++p )
                stats.add( tileOut[p] );
        }
    }
    if ( GDALClose( outDs ) != CE_None )
    {
        outDs = nullptr;
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "Failed to finalize SAM output (flush failed): " +
                                   opts.outputPath );
    }
    outGuard.ds = nullptr;
    outGuard.committed = true;

    context.reportProgress( 1.0, "SAM change complete" );
    Json::Value result( Json::objectValue );
    result["output"] = opts.outputPath;
    result["method"] = "sam";
    result["width"] = width;
    result["height"] = height;
    result["mean"] = static_cast<float>( stats.mean );
    result["stddev"] = static_cast<float>( stats.stddev() );
    return result;
}

Json::Value runIrMadStreaming( const GdalDatasetWrapper &beforeDs,
                               const GdalDatasetWrapper &afterDs,
                               int width, int height,
                               const ChangeAtomStreamingOptions &opts,
                               RSOperatorContext &context )
{
    constexpr int tile = kTileDim;
    const int bandCount = beforeDs.bandCount();
    const size_t B = static_cast<size_t>( bandCount );
    const size_t maxTilePixels = static_cast<size_t>( tile ) * tile;

    // Mirrors ChangeDetection::irMadChange's parameter handling.
    const int maxIterations = std::clamp( opts.maxIterations, 1, 100 );
    const double convThreshold = ( opts.convThreshold > 0.0 ) ? opts.convThreshold : 1e-4;

    std::vector<int> beforeBands, afterBands;
    beforeBands.reserve( B );
    afterBands.reserve( B );
    for ( size_t b = 0; b < B; ++b )
    {
        beforeBands.push_back( static_cast<int>( b ) + 1 );
        afterBands.push_back( static_cast<int>( b ) + 1 );
    }

    std::vector<float> beforeBip( maxTilePixels * B ), afterBip( maxTilePixels * B );
    std::vector<float> bandScratch( maxTilePixels ), tileOut( maxTilePixels );
    const float nan = std::numeric_limits<float>::quiet_NaN();

    // The per-pixel Chi-square weights are the only state that survives
    // between reweighting iterations; they are carried as one full-resolution
    // Float64 frame (8 B/px). Everything else streams 256x256 BIP tiles —
    // documented honestly in the header (still ~2B+6 frames less than the
    // legacy full-frame path). Keep the frame below the mask path's 2^31-byte
    // full-resolution budget instead of attempting an unbounded allocation.
    const size_t irMadPixelCount = static_cast<size_t>( width ) * height;
    constexpr size_t kMaxIrMadWeightPixels =
        static_cast<size_t>( std::numeric_limits<std::int32_t>::max() ) / sizeof( double );
    if ( irMadPixelCount > kMaxIrMadWeightPixels )
    {
        throw RSOperatorError(
            ErrorCode::InvalidParameter,
            "IR-MAD requires a full-resolution Float64 weight frame; raster too large "
            "(weight frame would exceed 2^31 bytes)" );
    }
    std::vector<double> weights( irMadPixelCount, 1.0 );
    std::vector<double> prevRho( B, 0.0 );
    cv::Mat AFinal, BFinal;
    std::vector<double> varMadFinal( B, 1.0 );
    std::vector<double> meanXFinal( B, 0.0 ), meanYFinal( B, 0.0 );
    bool haveSolution = false;

    const auto forEachTile = [&]( const auto &fn ) {
        for ( int y = 0; y < height; y += tile )
        {
            const int h = std::min( tile, height - y );
            for ( int x = 0; x < width; x += tile )
            {
                const int w = std::min( tile, width - x );
                context.throwIfCancelled();
                if ( !readTileBip( beforeDs, afterDs, beforeBands, afterBands,
                                   x, y, w, h, beforeBip, afterBip, bandScratch ) )
                {
                    throw RSOperatorError( ErrorCode::GdalError,
                                           "Failed to read input tile at (" +
                                               std::to_string( x ) + ", " + std::to_string( y ) + ")" );
                }
                fn( x, y, w, h, static_cast<size_t>( w ) * h );
            }
        }
    };

    // A pixel participates in the fit iff every before/after band is finite
    // (invalid pixels are NaN after the masked read). Same predicate as the
    // kernel's validIndices.
    const auto pixelValid = [&]( size_t p ) {
        for ( size_t b = 0; b < B; ++b )
        {
            if ( !std::isfinite( beforeBip[p * B + b] ) || !std::isfinite( afterBip[p * B + b] ) )
                return false;
        }
        return true;
    };

    for ( int iter = 0; iter < maxIterations; ++iter )
    {
        // Pass A: weighted sums (same accumulation order as the kernel).
        double sumW = 0.0;
        double sumW2 = 0.0;
        std::vector<double> sumX( B, 0.0 ), sumY( B, 0.0 );
        size_t iterValid = 0;
        forEachTile( [&]( int xOff, int yOff, int w, int h, size_t ) {
            for ( int row = 0; row < h; ++row )
            {
                for ( int col = 0; col < w; ++col )
                {
                    const size_t p = static_cast<size_t>( row ) * w + col;
                    if ( !pixelValid( p ) )
                        continue;
                    const double wgt =
                        weights[static_cast<size_t>( yOff + row ) * width + ( xOff + col )];
                    ++iterValid;
                    sumW += wgt;
                    sumW2 += wgt * wgt;
                    for ( size_t b = 0; b < B; ++b )
                    {
                        sumX[b] += wgt * static_cast<double>( beforeBip[p * B + b] );
                        sumY[b] += wgt * static_cast<double>( afterBip[p * B + b] );
                    }
                }
            }
        } );
        if ( iter == 0 && iterValid < B + 2 )
        {
            throw RSOperatorError(
                ErrorCode::ComputationError,
                "IR-MAD computation failed: Insufficient valid pixels for IR-MAD calculation." );
        }
        if ( sumW <= 1e-12 )
            break;

        const double invSumW = 1.0 / sumW;
        std::vector<double> meanX( B ), meanY( B );
        for ( size_t b = 0; b < B; ++b )
        {
            meanX[b] = sumX[b] * invSumW;
            meanY[b] = sumY[b] * invSumW;
        }

        // Pass B: weighted covariance matrices.
        double denom = sumW - ( sumW2 / sumW );
        if ( denom < 1.0 )
            denom = 1.0;
        const double covScale = 1.0 / denom;

        cv::Mat SXX = cv::Mat::zeros( bandCount, bandCount, CV_64F );
        cv::Mat SYY = cv::Mat::zeros( bandCount, bandCount, CV_64F );
        cv::Mat SXY = cv::Mat::zeros( bandCount, bandCount, CV_64F );
        std::vector<double> cx( B ), cy( B );
        forEachTile( [&]( int xOff, int yOff, int w, int h, size_t ) {
            for ( int row = 0; row < h; ++row )
            {
                for ( int col = 0; col < w; ++col )
                {
                    const size_t p = static_cast<size_t>( row ) * w + col;
                    if ( !pixelValid( p ) )
                        continue;
                    const double wgt =
                        weights[static_cast<size_t>( yOff + row ) * width + ( xOff + col )];
                    for ( size_t b = 0; b < B; ++b )
                    {
                        cx[b] = static_cast<double>( beforeBip[p * B + b] ) - meanX[b];
                        cy[b] = static_cast<double>( afterBip[p * B + b] ) - meanY[b];
                    }
                    for ( size_t r = 0; r < B; ++r )
                    {
                        for ( size_t c = 0; c < B; ++c )
                        {
                            SXX.at<double>( static_cast<int>( r ), static_cast<int>( c ) ) +=
                                wgt * cx[r] * cx[c];
                            SYY.at<double>( static_cast<int>( r ), static_cast<int>( c ) ) +=
                                wgt * cy[r] * cy[c];
                            SXY.at<double>( static_cast<int>( r ), static_cast<int>( c ) ) +=
                                wgt * cx[r] * cy[c];
                        }
                    }
                }
            }
        } );
        SXX *= covScale;
        SYY *= covScale;
        SXY *= covScale;

        // Trace-scaled diagonal regularization, sqrt-inverse, CCA (kernel recipe).
        const double epsXX = 1e-6 * cv::trace( SXX )[0] / static_cast<double>( bandCount );
        const double epsYY = 1e-6 * cv::trace( SYY )[0] / static_cast<double>( bandCount );
        for ( int b = 0; b < bandCount; ++b )
        {
            SXX.at<double>( b, b ) += std::max( epsXX, 1e-12 );
            SYY.at<double>( b, b ) += std::max( epsYY, 1e-12 );
        }

        const cv::Mat SXXInvSqrt = ChangeDetectionMAD::madSqrtInv( SXX );
        const cv::Mat SYYInvSqrt = ChangeDetectionMAD::madSqrtInv( SYY );
        if ( cv::countNonZero( SXXInvSqrt ) == 0 || cv::countNonZero( SYYInvSqrt ) == 0 )
            break;

        const cv::Mat H = SXXInvSqrt * SXY * SYYInvSqrt;
        cv::Mat D, Uh, VhT;
        cv::SVD::compute( H, D, Uh, VhT );

        cv::Mat A = SXXInvSqrt * Uh;
        cv::Mat Bmat = SYYInvSqrt * VhT.t();

        // Ensure canonical variate pairs are positively correlated.
        for ( int k = 0; k < bandCount; ++k )
        {
            const cv::Mat covK = A.col( k ).t() * SXY * Bmat.col( k );
            if ( covK.at<double>( 0, 0 ) < 0.0 )
                Bmat.col( k ) *= -1.0;
        }

        std::vector<double> curRho( B ), curVarMad( B );
        for ( size_t k = 0; k < B; ++k )
        {
            curRho[k] = std::clamp( D.at<double>( static_cast<int>( k ) ), 0.0, 1.0 );
            curVarMad[k] = std::max( 2.0 * ( 1.0 - curRho[k] ), 1e-6 );
        }

        AFinal = A;
        BFinal = Bmat;
        varMadFinal = curVarMad;
        meanXFinal = meanX;
        meanYFinal = meanY;
        haveSolution = true;

        double maxDeltaRho = 0.0;
        for ( size_t k = 0; k < B; ++k )
            maxDeltaRho = std::max( maxDeltaRho, std::abs( curRho[k] - prevRho[k] ) );
        prevRho = curRho;

        if ( iter > 0 && maxDeltaRho < convThreshold )
            break; // converged

        if ( iter + 1 < maxIterations )
        {
            // Pass C: refresh the Chi-square weights for the next iteration.
            forEachTile( [&]( int xOff, int yOff, int w, int h, size_t ) {
                for ( int row = 0; row < h; ++row )
                {
                    for ( int col = 0; col < w; ++col )
                    {
                        const size_t p = static_cast<size_t>( row ) * w + col;
                        if ( !pixelValid( p ) )
                            continue;
                        const double z = irMadPixelChiSquare(
                            beforeBip.data(), afterBip.data(), A, Bmat,
                            meanX, meanY, curVarMad, bandCount, p );
                        weights[static_cast<size_t>( yOff + row ) * width + ( xOff + col )] =
                            ChangeDetectionMAD::chiSquareUpperCdf( static_cast<double>( bandCount ), z );
                    }
                }
            } );
        }
        context.reportProgress(
            0.8 * static_cast<double>( iter + 1 ) / static_cast<double>( maxIterations ),
            "IR-MAD iteration " + std::to_string( iter + 1 ) );
    }

    if ( !haveSolution )
    {
        throw RSOperatorError(
            ErrorCode::ComputationError,
            "IR-MAD computation failed: IR-MAD failed: degenerate weights or "
            "empty transformation matrix" );
    }

    // Final transform pass: stream once more and write the output.
    QString outErr;
    GDALDatasetH outDs = createOutputTiff( QString::fromStdString( opts.outputPath ), width, height,
                                           1, static_cast<int>( GDT_Float32 ),
                                           beforeDs.geoTransform(), beforeDs.projection(), &outErr );
    if ( !outDs )
    {
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "Failed to create IR-MAD output raster: " +
                                   outErr.toStdString() );
    }
    DatasetFileGuard outGuard{ outDs, opts.outputPath, false };
    GDALRasterBandH outBand = GDALGetRasterBand( outDs, 1 );
    if ( outBand )
        GDALSetRasterNoDataValue( outBand, std::numeric_limits<double>::quiet_NaN() );

    StreamingMagnitudeStats stats;
    context.reportProgress( 0.9, "Writing IR-MAD chi-square" );
    forEachTile( [&]( int xOff, int yOff, int w, int h, size_t ) {
        for ( int row = 0; row < h; ++row )
        {
            for ( int col = 0; col < w; ++col )
            {
                const size_t p = static_cast<size_t>( row ) * w + col;
                if ( !pixelValid( p ) )
                {
                    tileOut[p] = nan;
                    continue;
                }
                tileOut[p] = static_cast<float>( irMadPixelChiSquare(
                    beforeBip.data(), afterBip.data(), AFinal, BFinal,
                    meanXFinal, meanYFinal, varMadFinal, bandCount, p ) );
            }
        }
        if ( GDALRasterIO( outBand, GF_Write, xOff, yOff, w, h, tileOut.data(),
                           w, h, GDT_Float32, 0, 0 ) != CE_None )
        {
            throw RSOperatorError( ErrorCode::FileNotWritable,
                                   "Failed to write IR-MAD tile at (" +
                                       std::to_string( xOff ) + ", " + std::to_string( yOff ) + ")" );
        }
        const size_t n = static_cast<size_t>( w ) * h;
        for ( size_t p = 0; p < n; ++p )
            stats.add( tileOut[p] );
    } );
    if ( GDALClose( outDs ) != CE_None )
    {
        outDs = nullptr;
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "Failed to finalize IR-MAD output (flush failed): " +
                                   opts.outputPath );
    }
    outGuard.ds = nullptr;
    outGuard.committed = true;

    context.reportProgress( 1.0, "IR-MAD complete" );
    Json::Value result( Json::objectValue );
    result["output"] = opts.outputPath;
    result["method"] = "irmad";
    result["width"] = width;
    result["height"] = height;
    result["mean"] = static_cast<float>( stats.mean );
    result["stddev"] = static_cast<float>( stats.stddev() );
    return result;
}

MaskDerivation thresholdRasterToMask( const std::string &inputPath,
                                      const ChangeStreamingOptions &opts,
                                      RSOperatorContext &context )
{
    constexpr int tile = kTileDim;
    ensureGdalInit();

    GdalDatasetWrapper inputDs;
    if ( !inputDs.open( QString::fromStdString( inputPath ) ) )
    {
        throw RSOperatorError( ErrorCode::GdalError,
                               "Failed to open input raster: " + inputPath );
    }
    const int width = inputDs.width();
    const int height = inputDs.height();
    if ( inputDs.bandCount() < 1 )
    {
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "Threshold input raster has no bands: " + inputPath );
    }
    if ( inputDs.bandCount() > 1 )
    {
        context.logWarning( "Threshold input has " + std::to_string( inputDs.bandCount() )
                            + " bands; only band 1 is used." );
    }

    // The mask derivation materializes a full-resolution byte mask (the
    // cleanup/MMU path's pre-existing behavior) — reject rasters that would
    // exceed 2^31 pixels instead of exhausting memory.
    const size_t pixelCount = static_cast<size_t>( width ) * height;
    if ( pixelCount > static_cast<size_t>( std::numeric_limits<std::int32_t>::max() ) )
    {
        throw RSOperatorError(
            ErrorCode::InvalidParameter,
            "Threshold mask path requires a full-resolution mask; raster too "
            "large (would exceed 2^31 pixels)" );
    }

    const size_t maxTilePixels = static_cast<size_t>( tile ) * tile;
    std::vector<float> tileBuf( maxTilePixels );

    StreamingMagnitudeStats magStats;
    for ( int y = 0; y < height; y += tile )
    {
        const int h = std::min( tile, height - y );
        for ( int x = 0; x < width; x += tile )
        {
            const int w = std::min( tile, width - x );
            const size_t n = static_cast<size_t>( w ) * h;
            context.throwIfCancelled();
            if ( !inputDs.readBandWindow( 1, x, y, w, h, tileBuf.data() ) )
            {
                throw RSOperatorError( ErrorCode::GdalError,
                                       "Failed to read input tile at (" +
                                           std::to_string( x ) + ", " + std::to_string( y ) + ")" );
            }
            {
                bool hasNd = false;
                double nd = inputDs.bandNoDataValue( 1, &hasNd );
                if ( hasNd && std::isfinite( nd ) ) {
                    const float ndF = static_cast<float>( nd );
                    for ( size_t p = 0; p < n; ++p ) {
                        float v = tileBuf[p];
                        if ( !std::isfinite( v ) || v == ndF )
                            tileBuf[p] = std::numeric_limits<float>::quiet_NaN();
                    }
                }
            }
            for ( size_t p = 0; p < n; ++p )
                magStats.add( tileBuf[p] );
        }
    }

    const Json::Value noRunIdentity{ Json::objectValue };
    return writeMaskFromMagnitude( inputPath, inputDs, width, height, opts, magStats, context,
                                   noRunIdentity );
}

} // namespace sicnu::operators::rs
