// rs_segment_map.cpp — Phase 10B Task 10B.1
#include "rs_segment_map.h"
#include "sicnu_logging.h"

#include <gdal.h>
#include <cpl_error.h>
#include <cpl_string.h>

#include <QFile>

#include <algorithm>
#include <cmath>

#include "geospatial/util/atomic_fs.h"

namespace
{

void removeIncompleteOutput( const QString &path )
{
    if ( path.isEmpty() )
        return;
    if ( QFile::exists( path ) )
        QFile::remove( path );
}

} // namespace

RsSegmentMap::RsSegmentMap( QVector<quint32> labels, int width, int height )
    : mLabels( std::move( labels ) )
    , mWidth( width )
    , mHeight( height )
{
}

RsSegmentMap::RsSegmentMap( const RsSegmentMap &other )
    : mLabels( other.mLabels )
    , mWidth( other.mWidth )
    , mHeight( other.mHeight )
{
}

RsSegmentMap &RsSegmentMap::operator=( const RsSegmentMap &other )
{
    if ( this != &other )
    {
        QWriteLocker writer( &mCacheLock );
        mLabels = other.mLabels;
        mWidth = other.mWidth;
        mHeight = other.mHeight;
        mSizeCache.clear();
        mSizeCacheBuilt = false;
        mCoordsCache.clear();
        mCoordsIndexBuilt = false;
    }
    return *this;
}

RsSegmentMap::RsSegmentMap( RsSegmentMap &&other ) noexcept
{
    QWriteLocker writer( &other.mCacheLock );
    mLabels = std::move( other.mLabels );
    mWidth = other.mWidth;
    mHeight = other.mHeight;
    other.mWidth = 0;
    other.mHeight = 0;
    other.mSizeCache.clear();
    other.mSizeCacheBuilt = false;
    other.mCoordsCache.clear();
    other.mCoordsIndexBuilt = false;
}

RsSegmentMap &RsSegmentMap::operator=( RsSegmentMap &&other ) noexcept
{
    if ( this != &other )
    {
        // Lock order mirrors copy-assign (this only): the moved-from source
        // is by convention an unspecified-state object, so resetting its
        // caches needs no synchronization with this. Locking both would
        // also create a theoretical dst→src vs src→dst deadlock for
        // cross-thread a=std::move(b) / b=std::move(a).
        QWriteLocker writer( &mCacheLock );
        mLabels = std::move( other.mLabels );
        mWidth = other.mWidth;
        mHeight = other.mHeight;
        // The destination's caches describe the OLD labels: leaving them
        // built would make every later pixelCount/pixelCoords answer from
        // stale data (the built flags short-circuit the rebuild).
        mSizeCache.clear();
        mSizeCacheBuilt = false;
        mCoordsCache.clear();
        mCoordsIndexBuilt = false;
        other.mWidth = 0;
        other.mHeight = 0;
        other.mSizeCache.clear();
        other.mSizeCacheBuilt = false;
        other.mCoordsCache.clear();
        other.mCoordsIndexBuilt = false;
    }
    return *this;
}

RsSegmentMap RsSegmentMap::fromGeoTIFF( const QString &path )
{
    SICNU_LOG_INFO( SicnuLogTags::Segmentation, QString( "Loading segment map from: %1" ).arg( path ) );

    GDALDatasetH ds = GDALOpen( path.toUtf8().constData(), GA_ReadOnly );
    if ( !ds )
    {
        SICNU_LOG_ERROR( SicnuLogTags::Segmentation, QString( "Failed to open segment raster: %1" ).arg( path ) );
        return {};
    }

    int w = GDALGetRasterXSize( ds );
    int h = GDALGetRasterYSize( ds );

    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    if ( !band )
    {
        GDALClose( ds );
        return {};
    }

    const size_t nPx = static_cast<size_t>(w) * static_cast<size_t>(h);
    GDALDataType dtype = GDALGetRasterDataType( band );
    QVector<quint32> labels( nPx );
    if ( dtype == GDT_UInt32 )
    {
        CPLErr err = GDALRasterIO( band, GF_Read, 0, 0, w, h,
                                   labels.data(), w, h, GDT_UInt32, 0, 0 );
        GDALClose( ds );
        if ( err != CE_None )
        {
            SICNU_LOG_ERROR( SicnuLogTags::Segmentation, "GDALRasterIO UInt32 failed for segment map" );
            return {};
        }
    }
    else if ( dtype == GDT_Int32 || dtype == GDT_Int16 || dtype == GDT_UInt16 || dtype == GDT_Byte )
    {
        // Direct integer read then cast, no float precision loss
        QVector<qint32> tmp( nPx );
        CPLErr err = GDALRasterIO( band, GF_Read, 0, 0, w, h,
                                   tmp.data(), w, h, GDT_Int32, 0, 0 );
        GDALClose( ds );
        if ( err != CE_None )
        {
            SICNU_LOG_ERROR( SicnuLogTags::Segmentation, "GDALRasterIO Int32 failed for segment map" );
            return {};
        }
        for ( size_t i = 0; i < nPx; ++i )
        {
            qint32 v = tmp[i];
            labels[i] = ( v <= 0 ) ? 0u : static_cast<quint32>( v );
        }
    }
    else
    {
        // Fallback: float path (legacy Float32 label rasters) — clamping and rounding
        QVector<float> floatBuf( nPx );
        CPLErr err = GDALRasterIO( band, GF_Read, 0, 0, w, h,
                                   floatBuf.data(), w, h, GDT_Float32, 0, 0 );
        GDALClose( ds );
        if ( err != CE_None )
        {
            SICNU_LOG_ERROR( SicnuLogTags::Segmentation, "GDALRasterIO failed for segment map" );
            return {};
        }
        for ( size_t i = 0; i < nPx; ++i )
        {
            float v = floatBuf[i];
            // Non-finite, negative and out-of-uint32-range values all map
            // to label 0 — the float->quint32 cast is UB outside the target
            // type's range (#853/#1801 review P3-6).
            // EN-40-F01: static_cast<float>(UINT32_MAX) rounds UP to 2^32
            // and the "-1.0f" rounds right back to 2^32, so the guard
            // compared against 2^32 and a Float32 4294967296.0f slipped
            // into the cast. Bound against the largest float strictly
            // below 2^32 instead.
            constexpr float kMaxUint32Representable = 4294967040.0f; // 2^32 - 256
            if ( !std::isfinite( v ) || v < 0.0f || v > kMaxUint32Representable )
                labels[i] = 0;
            else
                labels[i] = static_cast<quint32>( v + 0.5f );
        }
    }

    SICNU_LOG_SUCCESS( SicnuLogTags::Segmentation, QString( "Loaded segment map: %1x%2" ).arg( w ).arg( h ) );
    return RsSegmentMap( std::move( labels ), w, h );
}

bool RsSegmentMap::toGeoTIFF( const QString &path, const QString &refPath, QString *error ) const
{
    if ( isEmpty() )
    {
        if ( error )
            *error = QStringLiteral( "toGeoTIFF: empty segment map" );
        return false;
    }
    if ( path.isEmpty() )
    {
        if ( error )
            *error = QStringLiteral( "toGeoTIFF: empty output path" );
        return false;
    }

    // Fail closed when the reference raster cannot be opened: an unwritten
    // label image must never silently lose its georeferencing.
    GDALDatasetH srcDs = GDALOpen( refPath.toUtf8().constData(), GA_ReadOnly );
    if ( !srcDs )
    {
        if ( error )
            *error = QStringLiteral( "toGeoTIFF: cannot open reference raster: %1" ).arg( refPath );
        return false;
    }
    const int refW = GDALGetRasterXSize( srcDs );
    const int refH = GDALGetRasterYSize( srcDs );
    if ( refW != mWidth || refH != mHeight )
    {
        if ( error )
            *error = QStringLiteral( "toGeoTIFF: reference raster size %1x%2 != segment map %3x%4" )
                        .arg( refW )
                        .arg( refH )
                        .arg( mWidth )
                        .arg( mHeight );
        GDALClose( srcDs );
        return false;
    }

    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
    {
        if ( error )
            *error = QStringLiteral( "GTiff driver not available" );
        GDALClose( srcDs );
        return false;
    }

    // Stage beside the target and publish atomically (#1461): a failed or
    // interrupted write must never destroy a previous good output at the
    // final path (rs_class_raster / rs_post_process discipline).
    const QString tempPath = path + QStringLiteral( ".tmp~%1" ).arg( reinterpret_cast<quintptr>( this ) );

    char **papszOptions = nullptr;
    papszOptions = CSLSetNameValue( papszOptions, "COMPRESS", "LZW" );
    GDALDatasetH dstDs = GDALCreate( driver, tempPath.toUtf8().constData(),
                                     mWidth, mHeight, 1, GDT_UInt32, papszOptions );
    CSLDestroy( papszOptions );

    if ( !dstDs )
    {
        // A failed Create can still leave a partial staged file behind.
        removeIncompleteOutput( tempPath );
        if ( error )
            *error = QStringLiteral( "Cannot create output: %1" ).arg( path );
        GDALClose( srcDs );
        return false;
    }

    // Copy georeferencing from the reference raster.
    double geoTransform[6];
    if ( GDALGetGeoTransform( srcDs, geoTransform ) == CE_None )
        GDALSetGeoTransform( dstDs, geoTransform );
    const char *proj = GDALGetProjectionRef( srcDs );
    if ( proj && proj[0] )
        GDALSetProjection( dstDs, proj );
    GDALClose( srcDs );

    GDALRasterBandH outBand = GDALGetRasterBand( dstDs, 1 );
    // 0 = NoData (background / unclassified).
    GDALSetRasterNoDataValue( outBand, 0 );

    const auto &labels = mLabels;
    QVector<quint32> rowBuf( mWidth );
    for ( int r = 0; r < mHeight; ++r )
    {
        const size_t rowBase = static_cast<size_t>(r) * static_cast<size_t>(mWidth);
        for ( int c = 0; c < mWidth; ++c )
            rowBuf[c] = labels[static_cast<qsizetype>(rowBase + static_cast<size_t>(c))];
        if ( GDALRasterIO( outBand, GF_Write, 0, r, mWidth, 1,
                           rowBuf.data(), mWidth, 1, GDT_UInt32, 0, 0 ) != CE_None )
        {
            if ( error )
                *error = QStringLiteral( "RasterIO write failed at row %1" ).arg( r );
            GDALClose( dstDs );
            removeIncompleteOutput( tempPath );
            return false;
        }
    }

    GDALClose( dstDs );

    // Durability gate (atomic_fs.h contract): flush the staged bytes before
    // the rename commits the directory entry; publish via ReplaceFileW /
    // MoveFileExW on Windows so a locked target fails closed (#1178 / #1461).
    try
    {
        sicnu::geo::atomic_fs::fsyncFile( tempPath.toStdString() );
        sicnu::geo::atomic_fs::publishStagedFile( tempPath.toStdString(), path.toStdString() );
    }
    catch ( const sicnu::geo::GeoError &ex )
    {
        removeIncompleteOutput( tempPath );
        if ( error )
            *error = QStringLiteral( "Cannot finalize output: %1 (%2)" )
                        .arg( path, QString::fromUtf8( ex.what() ) );
        return false;
    }

    SICNU_LOG_SUCCESS( SicnuLogTags::Segmentation,
                       QStringLiteral( "Segment map written: %1 (%2x%3, NoData=0)" )
                         .arg( path )
                         .arg( mWidth )
                         .arg( mHeight ) );
    return true;
}

QSet<quint32> RsSegmentMap::uniqueLabels() const
{
    ensureSizeCache();
    QSet<quint32> result;
    for ( auto it = mSizeCache.constBegin(); it != mSizeCache.constEnd(); ++it )
        result.insert( it.key() );
    return result;
}

int RsSegmentMap::segmentCount() const
{
    ensureSizeCache();
    return mSizeCache.size();
}

void RsSegmentMap::ensureSizeCache() const
{
    {
        QReadLocker reader( &mCacheLock );
        if ( mSizeCacheBuilt )
            return;
    }
    QWriteLocker writer( &mCacheLock );
    if ( mSizeCacheBuilt )
        return;

    // Build into a local and publish with one move so no reader ever walks a
    // half-populated map even if it won the read-lock race on the flag.
    QMap<quint32, int64_t> sizes;
    for ( quint32 label : mLabels )
    {
        if ( label != 0 )
            ++sizes[label];
    }
    mSizeCache = std::move( sizes );
    mSizeCacheBuilt = true;
}

QVector<QPoint> RsSegmentMap::buildCoordsForSegment( quint32 segmentId ) const
{
    QVector<QPoint> coords;
    if ( segmentId == 0 || mLabels.isEmpty() )
        return coords;

    // Pre-size when size cache is available to avoid realloc churn.
    ensureSizeCache();
    const auto sizeIt = mSizeCache.constFind( segmentId );
    if ( sizeIt == mSizeCache.constEnd() )
        return coords;
    coords.reserve( sizeIt.value() );

    for ( int r = 0; r < mHeight; ++r )
    {
        const size_t rowBase = static_cast<size_t>(r) * static_cast<size_t>(mWidth);
        for ( int c = 0; c < mWidth; ++c )
        {
            if ( mLabels[static_cast<qsizetype>(rowBase + static_cast<size_t>(c))] == segmentId )
                coords.append( QPoint( c, r ) );
        }
    }
    return coords;
}

void RsSegmentMap::ensureCoordsIndex() const
{
    {
        QReadLocker reader( &mCacheLock );
        if ( mCoordsIndexBuilt )
            return;
    }
    // Must run before the write lock: ensureSizeCache takes mCacheLock itself
    // and QReadWriteLock is non-recursive.
    ensureSizeCache();
    QWriteLocker writer( &mCacheLock );
    if ( mCoordsIndexBuilt )
        return;

    // Reading mSizeCache needs no lock: ensureSizeCache() has completed and a
    // built size cache is immutable.
    QMap<quint32, QVector<QPoint>> index;
    // Reserve per segment to avoid realloc churn
    for ( auto it = mSizeCache.constBegin(); it != mSizeCache.constEnd(); ++it )
    {
        QVector<QPoint> v;
        v.reserve( static_cast<int>( std::min<int64_t>( it.value(), 1 << 20 ) ) );
        index.insert( it.key(), std::move( v ) );
    }
    for ( int r = 0; r < mHeight; ++r )
    {
        const size_t rowBase = static_cast<size_t>(r) * static_cast<size_t>(mWidth);
        for ( int c = 0; c < mWidth; ++c )
        {
            const quint32 sid = mLabels[static_cast<qsizetype>(rowBase + static_cast<size_t>(c))];
            if ( sid == 0 ) continue;
            auto it = index.find( sid );
            if ( it != index.end() )
                it.value().append( QPoint( c, r ) );
        }
    }
    mCoordsCache = std::move( index );
    mCoordsIndexBuilt = true;
}

QVector<QPoint> RsSegmentMap::pixelCoords( quint32 segmentId ) const
{
    if ( segmentId == 0 )
        return {};

    // Unknown ids resolve through the (locked-immutable) size cache first:
    // the answer is {} and the coords cache must not learn about them
    // (buildCoordsForSegment would insert an empty vector per missing id).
    ensureSizeCache();
    if ( !mSizeCache.contains( segmentId ) )
        return {};

    {
        QReadLocker reader( &mCacheLock );
        auto it = mCoordsCache.constFind( segmentId );
        if ( it != mCoordsCache.constEnd() )
            return it.value();
        if ( mCoordsIndexBuilt )
        {
            // Full inverted index is published; the id is absent from it.
            return {};
        }
    }

    if ( mSizeCache.size() > 8 )
    {
        // Many segments -> build full inverted index once instead of scanning W*H per segment
        ensureCoordsIndex();
        QReadLocker reader( &mCacheLock );
        auto it = mCoordsCache.constFind( segmentId );
        return it != mCoordsCache.constEnd() ? it.value() : QVector<QPoint>{};
    }

    QVector<QPoint> coords = buildCoordsForSegment( segmentId );
    QWriteLocker writer( &mCacheLock );
    mCoordsCache.insert( segmentId, coords );
    return coords;
}

QVector<QPoint> RsSegmentMap::samplePixelCoords( quint32 segmentId, int maxPoints ) const
{
    if ( segmentId == 0 || maxPoints <= 0 || mLabels.isEmpty() || mWidth <= 0 || mHeight <= 0 )
        return {};

    // Stride from the size cache, then one label scan. Never calls
    // ensureCoordsIndex — that index is a QPoint per non-zero pixel.
    ensureSizeCache();
    const auto sizeIt = mSizeCache.constFind( segmentId );
    if ( sizeIt == mSizeCache.constEnd() || sizeIt.value() <= 0 )
        return {};

    const int64_t total = sizeIt.value();
    const int64_t limit = maxPoints;
    // ceil(total / maxPoints) spans the segment and stays within maxPoints.
    int64_t stride = 1;
    if ( total > limit )
    {
        stride = total / limit;
        if ( total % limit != 0 )
            ++stride;
    }

    QVector<QPoint> coords;
    coords.reserve( static_cast<int>( std::min( total, limit ) ) );

    int64_t seen = 0;
    const qsizetype nLabels = mLabels.size();
    for ( int64_t r = 0; r < mHeight; ++r )
    {
        for ( int64_t c = 0; c < mWidth; ++c )
        {
            const size_t idx = static_cast<size_t>( r ) * static_cast<size_t>( mWidth )
                               + static_cast<size_t>( c );
            if ( idx >= static_cast<size_t>( nLabels ) )
                return coords;
            if ( mLabels[static_cast<qsizetype>( idx )] != segmentId )
                continue;
            if ( seen % stride == 0 )
            {
                coords.append( QPoint( static_cast<int>( c ), static_cast<int>( r ) ) );
                if ( coords.size() >= static_cast<qsizetype>( maxPoints ) )
                    return coords;
            }
            ++seen;
        }
    }
    return coords;
}

int RsSegmentMap::pixelCount( quint32 segmentId ) const
{
    if ( segmentId == 0 )
        return 0;

    ensureSizeCache();
    return static_cast<int>( mSizeCache.value( segmentId, 0 ) );
}

int64_t RsSegmentMap::pixelCount64( quint32 segmentId ) const
{
    if ( segmentId == 0 )
        return 0;

    ensureSizeCache();
    return mSizeCache.value( segmentId, 0 );
}
