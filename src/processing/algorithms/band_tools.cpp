// band_tools.cpp — File-level orchestration for the small band tools.
#include "operators/algorithms/band_tools.h"
#include "processing/gdal/staged_raster_output.h"

#include "operators/algorithms/image_enhancement.h"
#include "operators/algorithms/satellite_products.h"
#include "data/raster/gdal_block_stream.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "data/raster/gdal_multiband_block_stream.h"

#include <gdal.h>

#include <cmath>
#include <limits>

namespace
{
constexpr int kTileDim = ImageEnhancementStreaming::kTileDim;

bool fail( QString *errorMessage, const QString &message )
{
    if ( errorMessage )
        *errorMessage = message;
    return false;
}
}

float BandTools::bandNodata( GdalDatasetWrapper &src, int b )
{
    bool hasNd = false;
    const double nd = src.bandNoDataValue( b, &hasNd );
    return ( hasNd && std::isfinite( nd ) ) ? static_cast<float>( nd )
                                            : std::numeric_limits<float>::quiet_NaN();
}

bool BandTools::processBandRatioFile( const QString &sourcePath, const QString &outputPath,
                                      int numeratorBand, int denominatorBand,
                                      QString *errorMessage,
                                      const std::function<bool()> &isCancelled )
{
    if ( numeratorBand == denominatorBand )
        return fail( errorMessage, QStringLiteral( "分子波段与分母波段不能相同。" ) );

    GdalDatasetWrapper src;
    if ( !src.open( sourcePath ) )
        return fail( errorMessage, QStringLiteral( "无法打开输入栅格。" ) );

    const int bandCount = src.bandCount();
    if ( numeratorBand < 1 || numeratorBand > bandCount
         || denominatorBand < 1 || denominatorBand > bandCount )
        return fail( errorMessage, QStringLiteral( "波段序号超出范围（1–%1）。" ).arg( bandCount ) );

    // Resolve the two bands' declared sentinels so the ratio masks real
    // NoData (Platform 11.0 M4: propagate semantics; same discipline as the
    // IHS #380 masking) instead of silently emitting ratio 1.0 in holes.
    const float ndNumerator = bandNodata( src, numeratorBand );
    const float ndDenominator = bandNodata( src, denominatorBand );

    // Stream only the involved band pair (BIP tiles) — O(tile) memory, so the
    // legacy dialog's 2 GiB soft cap (silent rejection of large scenes) is gone.
    const std::vector<int> pair = { numeratorBand, denominatorBand };
    // EN-01-F03: stream into a staged sibling and publish atomically —
    // direct-to-target streaming truncated the previously published
    // artifact at outputPath on any cancel or IO failure.
    auto staged = sicnu::processing::makeStagedRasterOutput( outputPath, errorMessage );
    if ( !staged )
        return false;
    GdalStreamingOutput dst( staged->stagedPath(), src.width(), src.height(), 1, GDT_Float32,
                             src.geoTransform(), src.projection() );
    if ( !dst.isOpen() )
        return fail( errorMessage, QStringLiteral( "无法创建输出栅格。" ) );
    // Publish the masked-hole semantics (Platform 11.0 M4/F-18): masked
    // pixels are NaN AND the band declares it, so metadata-driven consumers
    // see the hole instead of an undeclared gap.
    dst.setBandNoDataValue( 1, std::numeric_limits<float>::quiet_NaN() );

    GdalMultibandBlockStream stream( src, pair, kTileDim, kTileDim );
    std::vector<float> numerator( static_cast<size_t>( kTileDim ) * kTileDim );
    std::vector<float> denominator( static_cast<size_t>( kTileDim ) * kTileDim );
    std::vector<float> out( static_cast<size_t>( kTileDim ) * kTileDim );

    const bool ok = stream.forEach( [&]( const GdalBlockStream::Tile & tile, const float *bip ) {
        if ( cancelled( isCancelled ) )
            return false;
        const size_t n = static_cast<size_t>( tile.width ) * tile.height;
        for ( size_t i = 0; i < n; ++i )
        {
            numerator[i] = bip[i * 2];
            denominator[i] = bip[i * 2 + 1];
        }
        ImageEnhancementStreaming::bandRatioTile( numerator.data(), denominator.data(),
                                                  out.data(), n, ndNumerator,
                                                  ndDenominator );
        return dst.writeTile( 1, tile, out.data() );
    } );
    if ( !ok && cancelled( isCancelled ) )
        dst.abandon();
    if ( cancelled( isCancelled ) )
        return fail( errorMessage, QStringLiteral( "已取消" ) );
    if ( !ok )
    {
        dst.abandon();
        return fail( errorMessage, QStringLiteral( "波段比值计算失败。" ) );
    }

    QString closeError;
    if ( !dst.closeWithError( &closeError ) )
        return fail( errorMessage, closeError );
    if ( !staged->publish( errorMessage ) )
        return false;
    return true;
}

bool BandTools::processRgbToIhsFile( const QString &sourcePath, const QString &outputPath,
                                     int redBand, int greenBand, int blueBand,
                                     QString *errorMessage,
                                     const std::function<bool()> &isCancelled )
{
    GdalDatasetWrapper src;
    if ( !src.open( sourcePath ) )
        return fail( errorMessage, QStringLiteral( "无法打开输入栅格。" ) );

    const int bandCount = src.bandCount();
    if ( redBand < 1 || redBand > bandCount || greenBand < 1 || greenBand > bandCount
         || blueBand < 1 || blueBand > bandCount )
        return fail( errorMessage, QStringLiteral( "波段序号超出范围（1–%1）。" ).arg( bandCount ) );

    // Resolve the three bands' declared sentinels so IHS masks real NoData
    // (panel #380 semantics) instead of propagating garbage components.
    const std::vector<int> triple = { redBand, greenBand, blueBand };
    const float ndR = bandNodata( src, redBand );
    const float ndG = bandNodata( src, greenBand );
    const float ndB = bandNodata( src, blueBand );

    // EN-01-F03: stream into a staged sibling and publish atomically —
    // direct-to-target streaming truncated the previously published
    // artifact at outputPath on any cancel or IO failure.
    auto staged = sicnu::processing::makeStagedRasterOutput( outputPath, errorMessage );
    if ( !staged )
        return false;
    GdalStreamingOutput dst( staged->stagedPath(), src.width(), src.height(), 3, GDT_Float32,
                             src.geoTransform(), src.projection() );
    if ( !dst.isOpen() )
        return fail( errorMessage, QStringLiteral( "无法创建输出栅格。" ) );
    // ihsTransformTile writes NaN holes for masked pixels; declaring them
    // keeps the holes machine-readable (band_ratio already declares NaN).
    for ( int ob = 1; ob <= 3; ++ob )
        dst.setBandNoDataValue( ob, std::numeric_limits<float>::quiet_NaN() );

    GdalMultibandBlockStream stream( src, triple, kTileDim, kTileDim );
    std::vector<float> outI( static_cast<size_t>( kTileDim ) * kTileDim );
    std::vector<float> outH( static_cast<size_t>( kTileDim ) * kTileDim );
    std::vector<float> outS( static_cast<size_t>( kTileDim ) * kTileDim );

    const bool ok = stream.forEach( [&]( const GdalBlockStream::Tile & tile, const float *bip ) {
        if ( cancelled( isCancelled ) )
            return false;
        const size_t n = static_cast<size_t>( tile.width ) * tile.height;
        ImageEnhancementStreaming::ihsTransformTile( bip, ndR, ndG, ndB,
                                                     outI.data(), outH.data(), outS.data(), n );
        return dst.writeTile( 1, tile, outI.data() )
               && dst.writeTile( 2, tile, outH.data() )
               && dst.writeTile( 3, tile, outS.data() );
    } );
    if ( !ok && cancelled( isCancelled ) )
        dst.abandon();
    if ( cancelled( isCancelled ) )
        return fail( errorMessage, QStringLiteral( "已取消" ) );
    if ( !ok )
    {
        dst.abandon();
        return fail( errorMessage, QStringLiteral( "IHS 变换失败。" ) );
    }

    QString closeError;
    if ( !dst.closeWithError( &closeError ) )
        return fail( errorMessage, closeError );
    if ( !staged->publish( errorMessage ) )
        return false;
    return true;
}

bool BandTools::processExtractBandsFile( const QString &sourcePath, const QString &outputPath,
                                         const QVector<int> &bands,
                                         QString *errorMessage,
                                         const std::function<bool()> &isCancelled )
{
    if ( bands.isEmpty() )
        return fail( errorMessage, QStringLiteral( "请至少选择一个波段。" ) );

    GdalDatasetWrapper src;
    if ( !src.open( sourcePath ) )
        return fail( errorMessage, QStringLiteral( "无法打开输入栅格。" ) );

    const int bandCount = src.bandCount();
    for ( int b : bands )
    {
        if ( b < 1 || b > bandCount )
            return fail( errorMessage, QStringLiteral( "波段序号超出范围（1–%1）。" ).arg( bandCount ) );
    }

    // Pure band copy: stream each requested band tile-by-tile into its output
    // plane (georeference copied from the source; output Float32, matching the
    // legacy single-band dialog path).
    // EN-01-F03: stream into a staged sibling and publish atomically —
    // direct-to-target streaming truncated the previously published
    // artifact at outputPath on any cancel or IO failure.
    auto staged = sicnu::processing::makeStagedRasterOutput( outputPath, errorMessage );
    if ( !staged )
        return false;
    GdalStreamingOutput dst( staged->stagedPath(), src.width(), src.height(), bands.size(), GDT_Float32,
                             src.geoTransform(), src.projection() );
    if ( !dst.isOpen() )
        return fail( errorMessage, QStringLiteral( "无法创建输出栅格。" ) );

    int outBand = 0;
    for ( int b : bands )
    {
        ++outBand;
        GdalBlockStream stream( src, b, kTileDim, kTileDim );
        const bool ok = stream.forEach( [&]( const GdalBlockStream::Tile & tile, const float *pixels ) {
            if ( cancelled( isCancelled ) )
                return false;
            return dst.writeTile( outBand, tile, pixels );
        } );
        if ( !ok && cancelled( isCancelled ) )
        {
            dst.abandon();
            return fail( errorMessage, QStringLiteral( "已取消" ) );
        }
        if ( !ok )
        {
            dst.abandon();
            return fail( errorMessage, QStringLiteral( "提取波段 %1 失败。" ).arg( b ) );
        }
    }

    // Provenance propagation: a pure band copy that silently drops the
    // NoData declaration pushes declared sentinels into valid-value space
    // (the next rs:spectral_index only NaN-izes *declared* sentinels), and
    // dropping SICNU_BAND_ROLE / WAVELENGTH degrades every downstream
    // consumer to positional band guessing; dropping the dataset-level
    // radiometric/numeric-scale stamps breaks the #680 domain resolution and
    // the ADR 0114 comparability checks of the calibration chain.
    for ( int ob = 0; ob < bands.size(); ++ob )
    {
        const int srcBand = bands[ ob ];
        bool hasNodata = false;
        const double nd = src.bandNoDataValue( srcBand, &hasNodata );
        // EN-01-F10: a failed provenance setter used to be ignored, so the
        // published copy silently lost the NoData/stamp contract its next
        // consumer relies on — fail the run instead (staged output discarded).
        if ( hasNodata && !dst.setBandNoDataValue( ob + 1, nd ) )
        {
            dst.abandon();
            return fail( errorMessage, QStringLiteral( "Failed to write the output NoData declaration." ) );
        }
        // Band-level affine stamps travel with the band (mixed stacks carry
        // them per band — #1740 review R2 P2-1).
        // F-S-processing-algorithms-02-01 (#2160): WAVELENGTH_UNITS was
        // dropped, so a micrometre product read back as nanometres.
        const char *bandKeys[] = { "SICNU_BAND_ROLE", "WAVELENGTH", "WAVELENGTH_UNITS", "FWHM",
                                   SatelliteProducts::kNumericScaleKey,
                                   SatelliteProducts::kNumericOffsetKey };
        for ( const char *key : bandKeys )
        {
            const QString v = src.bandMetadataItem( srcBand, key );
            if ( !v.isEmpty() && !dst.setBandMetadataItem( ob + 1, QLatin1String( key ), v ) )
            {
                dst.abandon();
                return fail( errorMessage, QStringLiteral( "Failed to write the output band metadata %1." ).arg( QLatin1String( key ) ) );
            }
        }
    }
    for ( const char *dsKey : { SatelliteProducts::kRadiometricStateKey,
                                SatelliteProducts::kNumericScaleKey,
                                SatelliteProducts::kNumericOffsetKey } )
    {
        const char *raw = GDALGetMetadataItem(
            static_cast<GDALDatasetH>( src.dataset() ), dsKey, nullptr );
        if ( raw && !dst.setMetadataItem( QLatin1String( dsKey ), QString::fromUtf8( raw ) ) )
        {
            dst.abandon();
            return fail( errorMessage, QStringLiteral( "Failed to write the output dataset metadata %1." ).arg( QLatin1String( dsKey ) ) );
        }
    }

    QString closeError;
    if ( !dst.closeWithError( &closeError ) )
        return fail( errorMessage, closeError );
    if ( !staged->publish( errorMessage ) )
        return false;
    return true;
}

bool BandTools::processContrastStretchFile( const QString &sourcePath, const QString &outputPath,
                                            const StretchSpec &spec,
                                            QString *errorMessage,
                                            const std::function<bool()> &isCancelled )
{
    GdalDatasetWrapper src;
    if ( !src.open( sourcePath ) )
        return fail( errorMessage, QStringLiteral( "无法打开输入栅格。" ) );

    const int bandCount = src.bandCount();
    // EN-01-F03: stream into a staged sibling and publish atomically —
    // direct-to-target streaming truncated the previously published
    // artifact at outputPath on any cancel or IO failure.
    auto staged = sicnu::processing::makeStagedRasterOutput( outputPath, errorMessage );
    if ( !staged )
        return false;
    GdalStreamingOutput dst( staged->stagedPath(), src.width(), src.height(), bandCount, GDT_Float32,
                             src.geoTransform(), src.projection() );
    if ( !dst.isOpen() )
        return fail( errorMessage, QStringLiteral( "无法创建输出栅格。" ) );
    // Stretched outputs are finite 0..255 (or finite piecewise control
    // values); NaN is the only hole marker that cannot collide with a valid
    // stretched sample. In particular, a source sentinel of 0 is also the
    // valid minimum after a linear stretch.
    for ( int ob = 1; ob <= bandCount; ++ob )
        dst.setBandNoDataValue( ob, std::numeric_limits<double>::quiet_NaN() );

    ImageEnhancementStreaming::StretchParams params;
    params.kind = spec.kind;
    params.clipPercent = spec.clipPercent;
    params.stddevK = spec.stddevK;
    params.piecewisePoints = spec.piecewisePoints;

    for ( int b = 1; b <= bandCount; ++b )
    {
        if ( cancelled( isCancelled ) )
        {
            dst.abandon();
            return fail( errorMessage, QStringLiteral( "已取消" ) );
        }
        QString bandError;
        if ( !ImageEnhancementStreaming::streamBandStretch( src, b, bandNodata( src, b ),
                                                            std::numeric_limits<float>::quiet_NaN(),
                                                            params, dst, kTileDim, &bandError ) )
        {
            dst.abandon();
            return fail( errorMessage, bandError );
        }
    }

    QString closeError;
    if ( !dst.closeWithError( &closeError ) )
        return fail( errorMessage, closeError );
    if ( !staged->publish( errorMessage ) )
        return false;
    return true;
}
