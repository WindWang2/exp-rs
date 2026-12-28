// patch_generator.cpp — patch spec generation.
#include "patch_generator.h"

#include "dataset_fingerprint.h"
#include "dataset_ids.h"

#include <QHash>
#include <QJsonObject>
#include <QMap>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace sicnu::dataset
{

QString patchStrategyToString( PatchStrategy strategy )
{
    switch ( strategy )
    {
        case PatchStrategy::FixedGrid: return QStringLiteral( "fixed_grid" );
        case PatchStrategy::SlidingWindow: return QStringLiteral( "sliding_window" );
        case PatchStrategy::Random: return QStringLiteral( "random" );
        case PatchStrategy::RoiCentered: return QStringLiteral( "roi_centered" );
        case PatchStrategy::ObjectCentered: return QStringLiteral( "object_centered" );
        case PatchStrategy::Stratified: return QStringLiteral( "stratified" );
    }
    return QString();
}

std::optional<PatchStrategy> patchStrategyFromString( const QString &text )
{
    if ( text == QLatin1String( "fixed_grid" ) )
        return PatchStrategy::FixedGrid;
    if ( text == QLatin1String( "sliding_window" ) )
        return PatchStrategy::SlidingWindow;
    if ( text == QLatin1String( "random" ) )
        return PatchStrategy::Random;
    if ( text == QLatin1String( "roi_centered" ) )
        return PatchStrategy::RoiCentered;
    if ( text == QLatin1String( "object_centered" ) )
        return PatchStrategy::ObjectCentered;
    if ( text == QLatin1String( "stratified" ) )
        return PatchStrategy::Stratified;
    return std::nullopt;
}

sicnu::data::Result<void> PatchGeneratorConfig::validate() const
{
    using Result = sicnu::data::Result<void>;
    auto fail = []( const QString &message ) {
        return Result::failure( Diagnostic{ QStringLiteral( "dataset.patch_config_invalid" ),
                                            message, DiagnosticSeverity::Error } );
    };
    if ( windowWidth <= 0 || windowHeight <= 0 )
        return fail( QStringLiteral( "window size must be positive" ) );
    if ( ( strategy == PatchStrategy::FixedGrid || strategy == PatchStrategy::SlidingWindow ) &&
         ( strideX <= 0 || strideY <= 0 ) )
        return fail( QStringLiteral( "grid strategies require positive strides" ) );
    if ( ( strategy == PatchStrategy::Random || strategy == PatchStrategy::Stratified ) &&
         randomCount <= 0 )
        return fail( QStringLiteral( "random strategies require randomCount > 0" ) );
    if ( ( strategy == PatchStrategy::Random || strategy == PatchStrategy::Stratified ) &&
         randomCount > kDefaultMaxBatchPatches )
        return fail( QStringLiteral( "random strategies generate %1 patches, exceeding the "
                                     "memory limit of %2" )
                         .arg( randomCount )
                         .arg( kDefaultMaxBatchPatches ) );
    if ( noDataMode == NoDataMode::MinValidFraction || noDataMode == NoDataMode::MaxNoDataFraction )
    {
        // NaN compares false against BOTH bounds, so it slipped through and
        // then silently failed every per-patch comparison (all patches
        // dropped by an unusable threshold). Inf is caught by the bounds;
        // the explicit non-finite check keeps the refusal about the VALUE.
        if ( !qIsFinite( noDataThreshold ) || noDataThreshold <= 0.0 ||
             noDataThreshold >= 1.0 )
            return fail( QStringLiteral( "fraction thresholds must be a finite number in (0,1)" ) );
    }
    return Result::success();
}

QJsonObject PatchGeneratorConfig::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "strategy" ), patchStrategyToString( strategy ) );
    json.insert( QStringLiteral( "window_width" ), windowWidth );
    json.insert( QStringLiteral( "window_height" ), windowHeight );
    json.insert( QStringLiteral( "stride_x" ), strideX );
    json.insert( QStringLiteral( "stride_y" ), strideY );
    json.insert( QStringLiteral( "random_count" ), randomCount );
    json.insert( QStringLiteral( "seed" ), qint64( seed ) );
    json.insert( QStringLiteral( "border_policy" ), borderPolicyToString( borderPolicy ) );
    json.insert( QStringLiteral( "nodata_mode" ), noDataModeToString( noDataMode ) );
    json.insert( QStringLiteral( "nodata_threshold" ), noDataThreshold );
    return json;
}

sicnu::data::Result<PatchGeneratorConfig> PatchGeneratorConfig::fromJson( const QJsonObject &json )
{
    using Result = sicnu::data::Result<PatchGeneratorConfig>;
    PatchGeneratorConfig config;
    const auto strategy =
        patchStrategyFromString( json.value( QStringLiteral( "strategy" ) ).toString() );
    if ( !strategy )
        return Result::failure( Diagnostic{ QStringLiteral( "dataset.patch_config_invalid" ),
                                            QStringLiteral( "strategy unknown" ),
                                            DiagnosticSeverity::Error } );
    config.strategy = *strategy;
    config.windowWidth = json.value( QStringLiteral( "window_width" ) ).toInteger( 256 );
    config.windowHeight = json.value( QStringLiteral( "window_height" ) ).toInteger( 256 );
    config.strideX = json.value( QStringLiteral( "stride_x" ) ).toInteger( 256 );
    config.strideY = json.value( QStringLiteral( "stride_y" ) ).toInteger( 256 );
    // Same memory bound as the grid strategies (F-S-dataset-04-09, #2165);
    // validate() refuses anything above it, and the clamp keeps a hostile
    // document from materialising the vector before that refusal.
    config.randomCount = qBound( 1, json.value( QStringLiteral( "random_count" ) ).toInt( 100 ),
                                 int( kDefaultMaxBatchPatches ) );
    config.seed = quint64( qMax<qint64>( 0, json.value( QStringLiteral( "seed" ) ).toInteger() ) );
    const auto border =
        borderPolicyFromString( json.value( QStringLiteral( "border_policy" ) ).toString() );
    if ( !border )
        return Result::failure( Diagnostic{ QStringLiteral( "dataset.patch_config_invalid" ),
                                            QStringLiteral( "border policy unknown" ),
                                            DiagnosticSeverity::Error } );
    config.borderPolicy = *border;
    const auto noData =
        noDataModeFromString( json.value( QStringLiteral( "nodata_mode" ) ).toString() );
    if ( !noData )
        return Result::failure( Diagnostic{ QStringLiteral( "dataset.patch_config_invalid" ),
                                            QStringLiteral( "nodata mode unknown" ),
                                            DiagnosticSeverity::Error } );
    config.noDataMode = *noData;
    config.noDataThreshold = json.value( QStringLiteral( "nodata_threshold" ) ).toDouble();
    const auto validated = config.validate();
    if ( !validated )
        return Result::failure( validated.diagnostics() );
    return Result::success( config );
}

QString PatchGenerator::configHash( const PatchGeneratorConfig &config )
{
    return makeDatasetFingerprint( config.toJson() ).toHex();
}

namespace
{

/// Applies BorderPolicy to one candidate window; returns false when the
/// policy says drop.
bool applyBorder( const PatchGeneratorConfig &config, const PixelWindow &candidate,
                  qint64 rasterWidth, qint64 rasterHeight, PixelWindow &out )
{
    // R33-T03 WP14: the ends are compared WITHOUT forming `x + width` —
    // at extreme extents that sum is signed overflow (UB). Both raster
    // extents and window sizes are positive here (refused upstream), so
    // the subtraction form is equivalent for every representable case.
    const bool inside =
        candidate.x >= 0 && candidate.y >= 0 &&
        candidate.x <= rasterWidth - candidate.width &&
        candidate.y <= rasterHeight - candidate.height;
    if ( inside )
    {
        out = candidate;
        return true;
    }
    switch ( config.borderPolicy )
    {
        case BorderPolicy::Drop:
            return false;
        case BorderPolicy::Clip:
        {
            const PixelWindow clipped = candidate.intersected(
                PixelWindow{ 0, 0, rasterWidth, rasterHeight } );
            if ( !clipped.isValid() )
                return false;
            out = clipped;
            return true;
        }
        case BorderPolicy::Pad:
        case BorderPolicy::Reflect:
        case BorderPolicy::Constant:
            // The window stays full-size; out-of-bounds pixels are filled at
            // READ time by the consumer (the spec records the policy).
            out = candidate;
            return true;
    }
    return false;
}

/// Applies the NoData policy; returns false when the patch is dropped.
bool applyNoData( const PatchGeneratorConfig &config,
                  const PatchGenerator::ValidFractionReader &reader, GeneratedPatch &patch )
{
    switch ( config.noDataMode )
    {
        case NoDataMode::Drop:
            // Drop means "keep only fully valid patches" (F-S-dataset-04-02,
            // #2165). The reader is required at generate() entry; the
            // defensive null check must not resurrect the fail-open branch.
            if ( !reader )
                return false;
            patch.validFraction = reader( patch.window );
            patch.validityFlag = patch.validFraction >= 1.0;
            return patch.validityFlag;
        case NoDataMode::KeepWithFlag:
            if ( reader )
                patch.validFraction = reader( patch.window );
            // Flag = "carries any valid pixel"; unknown fraction stays true.
            patch.validityFlag = patch.validFraction != 0.0;
            return true;
        case NoDataMode::MinValidFraction:
        {
            if ( !reader )
                return false; // entry-refused; never keep an unevaluated patch unflagged
            patch.validFraction = reader( patch.window );
            patch.validityFlag = patch.validFraction >= config.noDataThreshold;
            return patch.validityFlag;
        }
        case NoDataMode::MaxNoDataFraction:
        {
            // Contract: drop when the NODATA fraction exceeds the threshold.
            // validFraction is the VALID share, so the nodata share is
            // 1 - validFraction.
            if ( !reader )
                return false;
            patch.validFraction = reader( patch.window );
            patch.validityFlag = ( 1.0 - patch.validFraction ) <= config.noDataThreshold;
            return patch.validityFlag;
        }
    }
    return true;
}

/// Converts an anchor ground center into the top-left pixel of a candidate
/// window. Finite inputs can still overflow the qint64 conversion after the
/// geotransform division/subtraction, so representability is part of the
/// validity gate rather than an assumption.
bool anchoredWindowOrigin( const PatchAnchor &anchor, const GeoTransform &transform,
                           const PatchGeneratorConfig &config, qint64 &x, qint64 &y )
{
    if ( !std::isfinite( anchor.centerX ) || !std::isfinite( anchor.centerY ) )
        return false;
    const double pixelX = ( anchor.centerX - transform.values[0] ) / transform.values[1];
    const double pixelY = ( anchor.centerY - transform.values[3] ) / transform.values[5];
    const double left = std::floor( pixelX - double( config.windowWidth ) / 2.0 );
    const double top = std::floor( pixelY - double( config.windowHeight ) / 2.0 );
    constexpr double kInt64Min = -9223372036854775808.0;
    constexpr double kInt64ExclusiveMax = 9223372036854775808.0;
    if ( !std::isfinite( left ) || !std::isfinite( top ) ||
         left < kInt64Min || left >= kInt64ExclusiveMax ||
         top < kInt64Min || top >= kInt64ExclusiveMax )
        return false;
    x = static_cast<qint64>( left );
    y = static_cast<qint64>( top );
    return true;
}

} // namespace

sicnu::data::Result<QVector<GeneratedPatch>> PatchGenerator::generate(
    const PatchGeneratorConfig &config, qint64 rasterWidth, qint64 rasterHeight,
    const GeoTransform &transform, const ValidFractionReader &validFractionReader,
    const QVector<PatchAnchor> &anchors )
{
    using Result = sicnu::data::Result<QVector<GeneratedPatch>>;
    const auto validated = config.validate();
    if ( !validated )
        return Result::failure( validated.diagnostics() );
    if ( rasterWidth <= 0 || rasterHeight <= 0 )
        return Result::failure( Diagnostic{ QStringLiteral( "dataset.patch_config_invalid" ),
                                            QStringLiteral( "raster extent must be positive" ),
                                            DiagnosticSeverity::Error } );
    // swarm-review DAT-3: the anchor strategies divide ground → pixel by the
    // geotransform pixel size and silently substitute 1.0 when it is 0, so a
    // rotated or degenerate transform placed every window at a nonsense
    // position; groundFootprintForWindow's transform_rotated refusal was
    // swallowed into an empty footprint string (a patch claiming no ground
    // extent at all). Both are entry refusals now — fail closed instead of
    // emitting specs whose windows and footprints do not describe the raster.
    if ( !transform.isNorthUp() )
        return Result::failure( Diagnostic{
            QStringLiteral( "dataset.transform_rotated" ),
            QStringLiteral( "patch generation requires a north-up geotransform; "
                            "harmonize via the grid-contract adapter first" ),
            DiagnosticSeverity::Error } );
    if ( transform.values[1] == 0.0 || transform.values[5] == 0.0 )
        return Result::failure( Diagnostic{
            QStringLiteral( "dataset.patch_config_invalid" ),
            QStringLiteral( "geotransform pixel size must be non-zero on both axes" ),
            DiagnosticSeverity::Error } );
    const bool anchorStrategy = config.strategy == PatchStrategy::RoiCentered ||
                                config.strategy == PatchStrategy::ObjectCentered ||
                                config.strategy == PatchStrategy::Stratified;
    if ( anchorStrategy && anchors.isEmpty() )
    {
        return Result::failure( Diagnostic{ QStringLiteral( "dataset.patch_config_invalid" ),
                                            QStringLiteral( "anchor strategies require anchors" ),
                                            DiagnosticSeverity::Error } );
    }
    if ( anchorStrategy )
    {
        for ( const PatchAnchor &anchor : anchors )
        {
            if ( !std::isfinite( anchor.centerX ) || !std::isfinite( anchor.centerY ) )
            {
                return Result::failure( Diagnostic{
                    QStringLiteral( "dataset.patch_config_invalid" ),
                    QStringLiteral( "patch anchor centers must be finite coordinates" ),
                    DiagnosticSeverity::Error } );
            }
        }
    }
    // NoData policies that decide per patch are meaningless without the
    // fraction source: the old code kept every patch and marked it valid
    // (F-S-dataset-04-01, #2165). Refuse at entry instead of emitting specs
    // whose nodata fields claim an evaluation that never happened.
    if ( ( config.noDataMode == NoDataMode::Drop
           || config.noDataMode == NoDataMode::MinValidFraction
           || config.noDataMode == NoDataMode::MaxNoDataFraction )
         && !validFractionReader )
    {
        return Result::failure( Diagnostic{
            QStringLiteral( "dataset.patch_config_invalid" ),
            QStringLiteral( "NoData mode '%1' requires a valid-fraction reader" )
                .arg( noDataModeToString( config.noDataMode ) ),
            DiagnosticSeverity::Error } );
    }

    // BorderPolicy::Drop on extents smaller than window produces 0 patches
    if ( config.borderPolicy == BorderPolicy::Drop &&
         ( rasterWidth < config.windowWidth || rasterHeight < config.windowHeight ) )
    {
        return Result::success( {} );
    }

    // Memory bound check on batch generation (PERF-01)
    if ( config.strategy == PatchStrategy::FixedGrid ||
         config.strategy == PatchStrategy::SlidingWindow )
    {
        // Checked admission arithmetic (R33-T03): the naive
        // (rasterWidth + strideX - 1) sum is signed overflow at extreme
        // extents (UB), and a wrapping tilesX * tilesY could land BELOW the
        // batch cap and admit a nonsense enumeration. Ceil-div is computed
        // without forming the sum; the product is range-checked before use.
        const auto ceilDivPositive = []( qint64 value, qint64 divisor ) -> qint64 {
            const qint64 quotient = value / divisor;
            const qint64 remainder = value % divisor;
            return quotient + ( remainder != 0 ? 1 : 0 );
        };
        const qint64 tilesX = ceilDivPositive( rasterWidth, config.strideX );
        const qint64 tilesY = ceilDivPositive( rasterHeight, config.strideY );
        if ( tilesX != 0 && tilesY > std::numeric_limits<qint64>::max() / tilesX )
        {
            return Result::failure(
                Diagnostic{ QStringLiteral( "dataset.patch_config_invalid" ),
                            QStringLiteral( "grid patch count (%1 x %2 tiles) overflows qint64; "
                                            "refused instead of enumerating a wrapped count" )
                                .arg( tilesX )
                                .arg( tilesY ),
                            DiagnosticSeverity::Error } );
        }
        const qint64 totalExpected = tilesX * tilesY;
        if ( totalExpected > kDefaultMaxBatchPatches )
        {
            return Result::failure(
                Diagnostic{ QStringLiteral( "dataset.patch_budget_exceeded" ),
                            QStringLiteral( "grid generates %1 patches, exceeding memory limit %2; "
                                            "use streaming generation or increase stride" )
                                .arg( totalExpected )
                                .arg( kDefaultMaxBatchPatches ),
                            DiagnosticSeverity::Error } );
        }
    }

    if ( config.strategy == PatchStrategy::Stratified )
    {
        // EN-25-F06: stratified emits max(1, randomCount/classes) patches per
        // class, so exploding the class count bypassed the randomCount
        // admission gate (randomCount=1 x 100001 classes = 100001 patches).
        // Hold the exact expected emission — per class, min(perClass,
        // anchors) — to the same batch cap as the grid paths.
        QHash<QString, int> anchorsByClass;
        for ( const PatchAnchor &anchor : anchors )
            anchorsByClass[anchor.classCode]++;
        const int classes = anchorsByClass.size();
        const int perClass = classes > 0 ? std::max<int>( 1, config.randomCount / classes ) : 0;
        qint64 totalExpected = 0;
        for ( auto it = anchorsByClass.constBegin(); it != anchorsByClass.constEnd(); ++it )
            totalExpected += qMin<qint64>( perClass, it.value() );
        if ( totalExpected > kDefaultMaxBatchPatches )
        {
            return Result::failure(
                Diagnostic{ QStringLiteral( "dataset.patch_budget_exceeded" ),
                            QStringLiteral( "stratified generates %1 patches (classes=%2), "
                                            "exceeding memory limit %3" )
                                .arg( totalExpected )
                                .arg( classes )
                                .arg( kDefaultMaxBatchPatches ),
                            DiagnosticSeverity::Error } );
        }
    }

    const QString hash = configHash( config );
    QVector<GeneratedPatch> patches;
    // swarm-review DAT-3: first footprint refusal, propagated after the
    // enumeration instead of being flattened into an empty WKT string.
    std::optional<QVector<Diagnostic>> footprintFailure;

    auto emitPatch = [&]( const PixelWindow &candidate, const QString &anchorId,
                          const QString &classCode ) {
        PixelWindow window;
        if ( !applyBorder( config, candidate, rasterWidth, rasterHeight, window ) )
        {
            // BorderPolicy::Drop is RECORDED as a dropped spec, never
            // silently vanished (goal 34: no silent failures).
            GeneratedPatch dropped;
            dropped.window = candidate;
            dropped.borderApplied = config.borderPolicy;
            dropped.noDataApplied = config.noDataMode;
            dropped.generatorConfigHash = hash;
            dropped.anchorSampleId = anchorId;
            dropped.classCode = classCode;
            dropped.dropped = true;
            dropped.validityFlag = false;
            patches.append( dropped );
            return;
        }
        GeneratedPatch patch;
        patch.window = window;
        patch.borderApplied = config.borderPolicy;
        patch.noDataApplied = config.noDataMode;
        patch.generatorConfigHash = hash;
        patch.anchorSampleId = anchorId;
        patch.classCode = classCode;
        const auto footprint = groundFootprintForWindow( window, transform );
        if ( !footprint )
        {
            // swarm-review DAT-3: never swallow a footprint refusal into an
            // empty string — an empty footprint silently claims the patch has
            // no ground extent. Abort the enumeration with the typed error.
            footprintFailure = footprint.diagnostics();
            return;
        }
        patch.groundFootprintWkt = footprint.value();
        if ( !applyNoData( config, validFractionReader, patch ) )
        {
            patch.dropped = true; // recorded, not silently vanished
        }
        patches.append( patch );
    };

    switch ( config.strategy )
    {
        case PatchStrategy::FixedGrid:
        case PatchStrategy::SlidingWindow:
        {
            const auto windows = gridWindows( rasterWidth, rasterHeight, config.windowWidth,
                                              config.windowHeight, config.strideX,
                                              config.strideY );
            for ( const PixelWindow &window : windows )
                emitPatch( window, QString(), QString() );
            break;
        }
        case PatchStrategy::Random:
        {
            DeterministicRandom random(
                DeterministicRandom::seedFor( config.seed, QStringLiteral( "patch.random" ) ) );
            for ( int i = 0; i < config.randomCount; ++i )
            {
                const qint64 maxX = qMax<qint64>( 1, rasterWidth - 1 );
                const qint64 maxY = qMax<qint64>( 1, rasterHeight - 1 );
                const qint64 x = qint64( random.uniform01() * double( maxX ) );
                const qint64 y = qint64( random.uniform01() * double( maxY ) );
                emitPatch( PixelWindow{ x, y, config.windowWidth, config.windowHeight },
                           QString(), QString() );
            }
            break;
        }
        case PatchStrategy::Stratified:
        {
            // Round-robin over class buckets (shuffled inside each) keeps
            // per-class counts balanced without any RNG ordering leaks.
            DeterministicRandom random(
                DeterministicRandom::seedFor( config.seed, QStringLiteral( "patch.stratified" ) ) );
            QMap<QString, QVector<PatchAnchor>> byClass;
            for ( const PatchAnchor &anchor : anchors )
                byClass[anchor.classCode].append( anchor );
            for ( auto it = byClass.begin(); it != byClass.end(); ++it )
            {
                QVector<PatchAnchor> bucket = it.value();
                random.shuffle( bucket );
                const int perClass =
                    std::max<int>( 1, config.randomCount / byClass.size() );
                for ( int i = 0; i < perClass && i < bucket.size(); ++i )
                {
                    const PatchAnchor &anchor = bucket.at( i );
                    // Center the window on the anchor's ground position.
                    qint64 x = 0;
                    qint64 y = 0;
                    if ( !anchoredWindowOrigin( anchor, transform, config, x, y ) )
                    {
                        return Result::failure( Diagnostic{
                            QStringLiteral( "dataset.patch_config_invalid" ),
                            QStringLiteral( "patch anchor '%1' is outside the representable pixel grid" )
                                .arg( anchor.sampleId ),
                            DiagnosticSeverity::Error } );
                    }
                    emitPatch( PixelWindow{ x, y, config.windowWidth, config.windowHeight },
                               anchor.sampleId, anchor.classCode );
                }
            }
            break;
        }
        case PatchStrategy::RoiCentered:
        case PatchStrategy::ObjectCentered:
        {
            for ( const PatchAnchor &anchor : anchors )
            {
                qint64 x = 0;
                qint64 y = 0;
                if ( !anchoredWindowOrigin( anchor, transform, config, x, y ) )
                {
                    return Result::failure( Diagnostic{
                        QStringLiteral( "dataset.patch_config_invalid" ),
                        QStringLiteral( "patch anchor '%1' is outside the representable pixel grid" )
                            .arg( anchor.sampleId ),
                        DiagnosticSeverity::Error } );
                }
                emitPatch( PixelWindow{ x, y, config.windowWidth, config.windowHeight },
                           anchor.sampleId, anchor.classCode );
            }
            break;
        }
    }
    // swarm-review DAT-3: surface the footprint refusal rather than shipping
    // patches whose ground extent is silently missing.
    if ( footprintFailure )
        return Result::failure( *footprintFailure );
    return Result::success( patches );
}

SampleRecord PatchGenerator::toSampleRecord( const GeneratedPatch &patch,
                                             const QString &datasetVersionId,
                                             const PatchGeneratorConfig &config )
{
    SampleRecord sample;
    sample.setSampleId( SampleId::generate().toString() );
    sample.setDatasetVersionId( datasetVersionId );
    sample.setKind( SampleKind::Patch );
    sample.setGroupId( patch.anchorSampleId ); // anchored patches group by anchor
    PatchSample payload;
    payload.window = patch.window;
    payload.groundFootprintWkt = patch.groundFootprintWkt;
    payload.borderPolicy = patch.borderApplied;
    payload.noDataMode = patch.noDataApplied;
    payload.noDataThreshold = config.noDataThreshold;
    payload.validFraction = patch.validFraction;
    payload.validityFlag = patch.validityFlag;
    payload.generatorConfigHash = patch.generatorConfigHash;
    sample.payload() = payload;
    QJsonObject provenance;
    provenance.insert( QStringLiteral( "strategy" ), patchStrategyToString( config.strategy ) );
    provenance.insert( QStringLiteral( "generator_config_hash" ), patch.generatorConfigHash );
    provenance.insert( QStringLiteral( "dropped_by_policy" ), patch.dropped );
    if ( !patch.anchorSampleId.isEmpty() )
        provenance.insert( QStringLiteral( "anchor_sample" ), patch.anchorSampleId );
    sample.provenance() = provenance;
    return sample;
}

} // namespace sicnu::dataset
