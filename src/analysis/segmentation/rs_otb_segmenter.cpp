// rs_otb_segmenter.cpp — OTB CLI adapter (MeanShift + Watershed, raster mode).
#include "core/sicnu_url_redaction.h"
#include "rs_otb_segmenter.h"

#include "sicnu_logging.h"
#include "data/tool_path_manager.h"
#include "processing/framework/worker_process_guard.h"

#include <gdal.h>

#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <vector>

bool RsOtbSegmenter::isAvailable()
{
    return !ToolPathManager::instance().otbToolPath( QStringLiteral( "Segmentation" ) ).isEmpty();
}

bool RsOtbSegmenter::relabelAllVoidSegments( RsSegmentMap &segMap, const QString &rasterPath )
{
    if ( segMap.isEmpty() || rasterPath.isEmpty() )
        return false;

    GDALDatasetH srcDs = GDALOpen( rasterPath.toUtf8().constData(), GA_ReadOnly );
    if ( !srcDs )
        return false;
    const int width = GDALGetRasterXSize( srcDs );
    const int height = GDALGetRasterYSize( srcDs );
    const int bandCount = GDALGetRasterCount( srcDs );
    if ( width != segMap.width() || height != segMap.height() || bandCount < 1 )
    {
        GDALClose( srcDs );
        return false;
    }

    // Per-band declared finite sentinels; bands without one void only on
    // non-finite samples (the rs:obia_features any-band invalid convention).
    std::vector<float> sentinels( static_cast<size_t>( bandCount ), 0.0f );
    std::vector<bool> hasSentinel( static_cast<size_t>( bandCount ), false );
    for ( int b = 1; b <= bandCount; ++b )
    {
        GDALRasterBandH band = GDALGetRasterBand( srcDs, b );
        if ( !band )
        {
            GDALClose( srcDs );
            return false;
        }
        int hasNd = 0;
        const double nd = GDALGetRasterNoDataValue( band, &hasNd );
        if ( hasNd && std::isfinite( nd ) )
        {
            sentinels[static_cast<size_t>( b - 1 )] = static_cast<float>( nd );
            hasSentinel[static_cast<size_t>( b - 1 )] = true;
        }
    }

    const size_t nPixels = static_cast<size_t>( width ) * static_cast<size_t>( height );
    const QVector<quint32> &labels = segMap.labels();

    // 1 byte/px void mask (row-block reads, #648 convention): a pixel is void
    // when ANY band hits its declared sentinel or is non-finite.
    std::vector<char> pixelVoid( nPixels, 0 );
    {
        constexpr int kBlockRows = 256;
        std::vector<float> rowBlock;
        for ( int y = 0; y < height; y += kBlockRows )
        {
            const int rows = std::min( kBlockRows, height - y );
            for ( int b = 1; b <= bandCount; ++b )
            {
                GDALRasterBandH band = GDALGetRasterBand( srcDs, b );
                rowBlock.assign( static_cast<size_t>( width ) * rows, 0.0f );
                if ( GDALRasterIO( band, GF_Read, 0, y, width, rows, rowBlock.data(),
                                   width, rows, GDT_Float32, 0, 0 ) != CE_None )
                {
                    GDALClose( srcDs );
                    return false;
                }
                const bool bHasSentinel = hasSentinel[static_cast<size_t>( b - 1 )];
                const float sentinel = sentinels[static_cast<size_t>( b - 1 )];
                for ( int r = 0; r < rows; ++r )
                {
                    const float *row = rowBlock.data() + static_cast<size_t>( r ) * width;
                    char *voidRow = pixelVoid.data()
                                    + static_cast<size_t>( y + r ) * width;
                    for ( int x = 0; x < width; ++x )
                    {
                        const float v = row[x];
                        if ( !std::isfinite( v ) || ( bHasSentinel && v == sentinel ) )
                            voidRow[x] = 1;
                    }
                }
            }
        }
    }
    GDALClose( srcDs );

    // A label survives when it owns at least one non-void pixel; all-void
    // segments (fake objects clustered from sentinel regions) relabel to 0.
    QHash<quint32, bool> alive;
    alive.reserve( 1024 );
    for ( size_t i = 0; i < nPixels; ++i )
    {
        const quint32 label = labels[static_cast<qsizetype>( i )];
        if ( label != 0 && !pixelVoid[i] )
            alive[label] = true;
    }
    QVector<quint32> relabeled = labels;
    bool changed = false;
    for ( size_t i = 0; i < nPixels; ++i )
    {
        const quint32 label = relabeled[static_cast<qsizetype>( i )];
        if ( label != 0 && !alive.contains( label ) )
        {
            relabeled[static_cast<qsizetype>( i )] = 0;
            changed = true;
        }
    }
    if ( changed )
        segMap = RsSegmentMap( std::move( relabeled ), segMap.width(), segMap.height() );
    return true;
}

RsSegmenterResult RsOtbSegmenter::segment(
    const QString &rasterPath,
    const RsLevelSpec &spec,
    const std::function<bool()> &isCanceled )
{
    RsSegmenterResult result;

    if ( rasterPath.isEmpty() || !QFile::exists( rasterPath ) )
    {
        result.errorMessage = QObject::tr( "OTB segmenter: input raster missing: %1" ).arg( rasterPath );
        return result;
    }

    const QString program = ToolPathManager::instance().otbToolPath( QStringLiteral( "Segmentation" ) );
    if ( program.isEmpty() )
    {
        result.errorMessage = QObject::tr(
            "OTB Segmentation CLI not found — set SICNU_OTB_PATH or install OTB. "
            "Hierarchical OBIA primary segmenters require OTB (no silent teaching fallback)." );
        return result;
    }

    QTemporaryDir tempDir;
    if ( !tempDir.isValid() )
    {
        result.errorMessage = QObject::tr( "Cannot create temporary directory for OTB output" );
        return result;
    }

    const QString labelOut = tempDir.path() + QStringLiteral( "/labels.tif" );

    QStringList args;
    args << QStringLiteral( "-in" ) << rasterPath;
    args << QStringLiteral( "-mode" ) << QStringLiteral( "raster" );

    switch ( spec.filter )
    {
        case RsLevelSpec::Filter::MeanShift:
            args << QStringLiteral( "-filter" ) << QStringLiteral( "meanshift" );
            args << QStringLiteral( "-filter.meanshift.spatialr" ) << QString::number( spec.spatialRadius );
            args << QStringLiteral( "-filter.meanshift.ranger" ) << QString::number( spec.rangeRadius, 'f', 2 );
            args << QStringLiteral( "-filter.meanshift.minsize" ) << QString::number( spec.minRegionSize );
            args << QStringLiteral( "-filter.meanshift.maxiter" ) << QString::number( spec.maxIterations );
            args << QStringLiteral( "-filter.meanshift.thres" ) << QString::number( spec.threshold, 'f', 4 );
            break;
        case RsLevelSpec::Filter::Watershed:
            args << QStringLiteral( "-filter" ) << QStringLiteral( "watershed" );
            args << QStringLiteral( "-filter.watershed.threshold" )
                 << QString::number( spec.watershedThreshold, 'f', 4 );
            break;
    }

    args << QStringLiteral( "-mode.raster.out" ) << labelOut << QStringLiteral( "uint32" );

    const QString cmdLine = program + QLatin1Char( ' ' ) + args.join( QLatin1Char( ' ' ) );
    SICNU_LOG_INFO( SicnuLogTags::Segmentation,
                    QStringLiteral( "RsOtbSegmenter: %1" ).arg( sicnu::urlredaction::redactLocatorForDisplay( cmdLine ) ) );

    QProcess proc;
    proc.setProcessChannelMode( QProcess::MergedChannels );
    // EN-40-F02: OTB spawns helpers of its own; a kill of the direct child
    // alone would leave the tree writing. Contain the tree.
    sicnu::processing::WorkerProcessGuard containment;
    containment.attach( proc );
    proc.start( program, args );

    if ( !proc.waitForStarted( 5000 ) )
    {
        result.errorMessage = QObject::tr( "Failed to start OTB Segmentation: %1" ).arg( proc.errorString() );
        return result;
    }
    containment.armAfterStart( proc );

    // EN-30-F15 / EN-40-F02: an OTB process that hangs (waiting on an
    // unreachable input or network mount, or deadlocked) used to block the
    // caller forever when the user did not cancel. Same wall-clock budget as
    // the OTB tool wrapper (otb_tool_wrapper.cpp) — a hung run ends as a
    // typed timeout, never an unbounded wait.
    QElapsedTimer watchdog;
    watchdog.start();
    constexpr qint64 kMaxRuntimeMs = 60 * 60 * 1000;
    while ( proc.state() == QProcess::Running )
    {
        if ( isCanceled && isCanceled() )
        {
            containment.terminateTree( proc );
            result.errorMessage = QObject::tr( "OTB segmentation canceled" );
            return result;
        }
        if ( watchdog.elapsed() > kMaxRuntimeMs )
        {
            containment.terminateTree( proc );
            result.errorMessage = QObject::tr( "OTB Segmentation timed out after %1 s and was terminated." )
                                      .arg( kMaxRuntimeMs / 1000 );
            return result;
        }
        proc.waitForReadyRead( 100 );
        const QByteArray output = proc.readAllStandardOutput();
        if ( !output.isEmpty() )
            SICNU_LOG_INFO( SicnuLogTags::Segmentation, QString::fromUtf8( output ) );
    }

    proc.waitForFinished( -1 );

    // A signal-killed tool reports exitCode()==0 with CrashExit. A label
    // GeoTIFF written before the crash must not be loaded as success
    // (#2737). Cancel already returned above and is not a success either.
    if ( proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0 )
    {
        const QString output = QString::fromUtf8( proc.readAllStandardOutput() );
        if ( proc.exitStatus() != QProcess::NormalExit )
        {
            result.errorMessage = QObject::tr( "OTB Segmentation crashed (killed by signal): %1" )
                                    .arg( output );
        }
        else
        {
            result.errorMessage = QObject::tr( "OTB Segmentation failed (exit %1): %2" )
                                    .arg( proc.exitCode() )
                                    .arg( output );
        }
        return result;
    }

    if ( !QFile::exists( labelOut ) )
    {
        result.errorMessage = QObject::tr( "OTB did not produce label image: %1" ).arg( labelOut );
        return result;
    }

    result.segMap = RsSegmentMap::fromGeoTIFF( labelOut );
    if ( result.segMap.isEmpty() )
    {
        result.errorMessage = QObject::tr( "Failed to load OTB label image into memory" );
        return result;
    }

    // Optional size check against source
    GDALDatasetH srcDs = GDALOpen( rasterPath.toUtf8().constData(), GA_ReadOnly );
    if ( srcDs )
    {
        const int srcW = GDALGetRasterXSize( srcDs );
        const int srcH = GDALGetRasterYSize( srcDs );
        GDALClose( srcDs );
        if ( result.segMap.width() != srcW || result.segMap.height() != srcH )
        {
            result.errorMessage = QObject::tr( "OTB label size mismatch: %1x%2 vs source %3x%4" )
                                    .arg( result.segMap.width() )
                                    .arg( result.segMap.height() )
                                    .arg( srcW )
                                    .arg( srcH );
            result.segMap = RsSegmentMap();
            return result;
        }
    }

    // Void contract: declared-sentinel regions must not survive as fake
    // objects (R5 NoData audit). EN-30-F16: a relabel pass that fails
    // (source unreadable, transient I/O, grid mismatch) fails the run —
    // returning ok with void regions still labelled as objects would hand
    // the caller exactly the fake objects the contract forbids, and the
    // only log line was invisible to the pipeline.
    if ( !relabelAllVoidSegments( result.segMap, rasterPath ) )
    {
        result.errorMessage = QObject::tr( "OTB segmentation succeeded but the void relabel pass "
                                           "failed (input unreadable or grid mismatch): %1" )
                                  .arg( rasterPath );
        result.segMap = RsSegmentMap();
        return result;
    }

    result.ok = true;
    SICNU_LOG_SUCCESS( SicnuLogTags::Segmentation,
                       QStringLiteral( "RsOtbSegmenter complete: %1 segments" )
                         .arg( result.segMap.segmentCount() ) );
    return result;
}
