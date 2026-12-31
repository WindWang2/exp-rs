// rs_class_raster.cpp — Class-raster paint + optional polygonize.
#include "rs_class_raster.h"

#include "sicnu_logging.h"

#include <gdal.h>
#include <gdal_alg.h>
#include <cpl_string.h>
#include <ogr_api.h>
#include <ogr_srs_api.h>

#include <QFile>
#include <QFileInfo>

#include <algorithm>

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

void removeShapefileWithSidecars( const QString &shpPath )
{
    if ( shpPath.isEmpty() )
        return;
    // Main .shp file
    removeIncompleteOutput( shpPath );
    // ESRI shapefile sidecars: same basename, different extensions.
    const QFileInfo fi( shpPath );
    const QString dir = fi.absolutePath();
    const QString base = fi.completeBaseName();
    // completeBaseName for "foo.shp" is "foo"; for "foo.shp.tmp~123" is "foo.shp"
    // Handle both cases by trying the raw path with sidecar suffix and the
    // canonical base+ext variant.
    const QStringList exts{ QStringLiteral( ".dbf" ), QStringLiteral( ".shx" ),
                            QStringLiteral( ".prj" ), QStringLiteral( ".cpg" ),
                            QStringLiteral( ".qpj" ) };
    for ( const QString &ext : exts )
    {
        // Candidate 1: direct suffix append (covers ".shp.tmp~123" temp datasets)
        QFile::remove( shpPath + ext );
        // Candidate 2: dir/base + ext (covers normal "foo.shp" -> "foo.dbf")
        QFile::remove( dir + QLatin1Char( '/' ) + base + ext );
        // Candidate 3: strip one extension if tempPath contains ".shp."
        // e.g. "foo.shp.tmp~123" -> "foo.tmp~123.dbf" is not needed — the
        // shapefile driver consistently creates sidecars as "<dataset>.dbf",
        // but be defensive.
    }
}


} // namespace

RsClassRasterResult RsClassRaster::paint(
    const RsSegmentMap &segMap,
    const QMap<quint32, int> &segmentClasses,
    const QString &referenceRasterPath,
    const QString &outputPath,
    const QHash<int, QColor> &classColors )
{
    RsClassRasterResult result;

    if ( segMap.isEmpty() )
    {
        result.errorMessage = QStringLiteral( "paint: empty segment map" );
        return result;
    }
    if ( outputPath.isEmpty() )
    {
        result.errorMessage = QStringLiteral( "paint: empty output path" );
        return result;
    }

    // Class ids must be >= 0; 0 is the documented NoData/unclassified value
    // (header + RsClassRaster::paint's "Segments absent from segmentClasses
    // paint as 0" caller contract, and the pixel pipeline writes
    // ignoreOptions.unclassifiedValue the same way). Only negatives are
    // refused: a negative id cannot be represented in the Byte/UInt16
    // output dtype.
    for ( auto it = segmentClasses.constBegin(); it != segmentClasses.constEnd(); ++it )
    {
        if ( it.value() < 0 )
        {
            result.errorMessage = QStringLiteral(
                "paint: class ids must be >= 0 (got %1 for segment %2); 0 is NoData" )
                                    .arg( it.value() )
                                    .arg( it.key() );
            return result;
        }
    }

    const int w = segMap.width();
    const int h = segMap.height();

    int maxClassId = 0;
    for ( auto it = segmentClasses.constBegin(); it != segmentClasses.constEnd(); ++it )
        maxClassId = std::max( maxClassId, it.value() );

    if ( maxClassId > 65535 )
    {
        result.errorMessage = QStringLiteral( "Class ID %1 exceeds UInt16 range" ).arg( maxClassId );
        return result;
    }

    const bool useUInt16 = maxClassId > 255;
    const GDALDataType outType = useUInt16 ? GDT_UInt16 : GDT_Byte;

    // Copy georeferencing from reference when available; fail on grid size mismatch before creating output.
    double geoTransform[6];
    bool hasGeoTransform = false;
    QString projStr;
    if ( !referenceRasterPath.isEmpty() )
    {
        GDALDatasetH srcDs = GDALOpen( referenceRasterPath.toUtf8().constData(), GA_ReadOnly );
        if ( !srcDs )
        {
            // The reference defines the output's CRS and affine grid; carrying
            // on would publish an un-georeferenced class raster under ok=true.
            result.errorMessage = QStringLiteral(
                                     "paint: cannot open reference raster: %1" )
                                   .arg( referenceRasterPath );
            return result;
        }
        const int refW = GDALGetRasterXSize( srcDs );
        const int refH = GDALGetRasterYSize( srcDs );
        if ( refW != w || refH != h )
        {
            result.errorMessage = QStringLiteral(
                                     "paint: reference raster size %1x%2 != segment map %3x%4" )
                                   .arg( refW )
                                   .arg( refH )
                                   .arg( w )
                                   .arg( h );
            GDALClose( srcDs );
            return result;
        }

        if ( GDALGetGeoTransform( srcDs, geoTransform ) == CE_None )
            hasGeoTransform = true;
        const char *proj = GDALGetProjectionRef( srcDs );
        if ( proj && proj[0] )
            projStr = QString::fromUtf8( proj );
        GDALClose( srcDs );
    }

    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
    {
        result.errorMessage = QStringLiteral( "GTiff driver not available" );
        return result;
    }

    // Unique staging path from atomic_fs (pid + counter + random entropy):
    // the previous ".tmp~<address-of-segMap>" discriminator was process-local,
    // so two PROCESSES painting the same output concurrently picked the same
    // staging name and interleaved row writes into one corrupt GeoTIFF that
    // passed the fsync gate. GDALCreate refuses an existing target, hence the
    // reserved (non-pre-created) variant.
    const QString tempPath = QString::fromStdString(
      sicnu::geo::atomic_fs::reservedStagedPathFor( outputPath.toStdString() ) );

    char **papszOptions = nullptr;
    papszOptions = CSLSetNameValue( papszOptions, "COMPRESS", "LZW" );
    GDALDatasetH dstDs = GDALCreate( driver, tempPath.toUtf8().constData(),
                                     w, h, 1, outType, papszOptions );
    CSLDestroy( papszOptions );

    if ( !dstDs )
    {
        result.errorMessage = QStringLiteral( "Cannot create output: %1" ).arg( outputPath );
        return result;
    }

    if ( hasGeoTransform )
        GDALSetGeoTransform( dstDs, geoTransform );
    if ( !projStr.isEmpty() )
        GDALSetProjection( dstDs, projStr.toUtf8().constData() );

    GDALRasterBandH outBand = GDALGetRasterBand( dstDs, 1 );
    // 0 = NoData / unclassified (class ids are ≥ 1).
    GDALSetRasterNoDataValue( outBand, 0 );

    if ( !useUInt16 && !classColors.isEmpty() )
    {
        GDALColorTableH ct = GDALCreateColorTable( GPI_RGB );
        GDALColorEntry nodataColor = { 0, 0, 0, 0 };
        GDALSetColorEntry( ct, 0, &nodataColor );
        for ( auto it = classColors.constBegin(); it != classColors.constEnd(); ++it )
        {
            if ( it.key() <= 0 )
                continue;
            GDALColorEntry ce;
            ce.c1 = static_cast<short>( it.value().red() );
            ce.c2 = static_cast<short>( it.value().green() );
            ce.c3 = static_cast<short>( it.value().blue() );
            ce.c4 = 255;
            GDALSetColorEntry( ct, it.key(), &ce );
        }
        GDALSetRasterColorTable( outBand, ct );
        GDALSetRasterColorInterpretation( outBand, GCI_PaletteIndex );
        GDALDestroyColorTable( ct );
    }

    const quint32 *labels = segMap.labels().constData();
    quint64 totalPixels = 0;

    if ( useUInt16 )
    {
        QVector<quint16> rowBuf( w );
        for ( int r = 0; r < h; ++r )
        {
            for ( int c = 0; c < w; ++c )
            {
                const size_t idx = static_cast<size_t>(r) * static_cast<size_t>(w) + static_cast<size_t>(c);
                const quint32 segId = labels[idx];
                if ( segId == 0 )
                {
                    rowBuf[c] = 0;
                    continue;
                }
                const auto it = segmentClasses.constFind( segId );
                if ( it != segmentClasses.constEnd() && it.value() > 0 )
                {
                    rowBuf[c] = static_cast<quint16>( it.value() );
                    ++totalPixels;
                }
                else
                {
                    rowBuf[c] = 0;
                }
            }
            if ( GDALRasterIO( outBand, GF_Write, 0, r, w, 1,
                               rowBuf.data(), w, 1, GDT_UInt16, 0, 0 ) != CE_None )
            {
                result.errorMessage = QStringLiteral( "RasterIO write failed at row %1" ).arg( r );
                GDALClose( dstDs );
                removeIncompleteOutput( tempPath );
                return result;
            }
        }
    }
    else
    {
        QVector<quint8> rowBuf( w );
        for ( int r = 0; r < h; ++r )
        {
            for ( int c = 0; c < w; ++c )
            {
                const size_t idx = static_cast<size_t>(r) * static_cast<size_t>(w) + static_cast<size_t>(c);
                const quint32 segId = labels[idx];
                if ( segId == 0 )
                {
                    rowBuf[c] = 0;
                    continue;
                }
                const auto it = segmentClasses.constFind( segId );
                if ( it != segmentClasses.constEnd() && it.value() > 0 )
                {
                    rowBuf[c] = static_cast<quint8>( it.value() );
                    ++totalPixels;
                }
                else
                {
                    rowBuf[c] = 0;
                }
            }
            if ( GDALRasterIO( outBand, GF_Write, 0, r, w, 1,
                               rowBuf.data(), w, 1, GDT_Byte, 0, 0 ) != CE_None )
            {
                result.errorMessage = QStringLiteral( "RasterIO write failed at row %1" ).arg( r );
                GDALClose( dstDs );
                removeIncompleteOutput( tempPath );
                return result;
            }
        }
    }

    // GDALClose is the final flush: a deferred write failure (disk full,
    // quota) surfaces HERE, not at the per-row RasterIO. Discarding the
    // CPLErr published a truncated GeoTIFF as ok=true.
    if ( GDALClose( dstDs ) != CE_None )
    {
        removeIncompleteOutput( tempPath );
        result.errorMessage = QStringLiteral( "Cannot finalize output: GDALClose failed" );
        return result;
    }

    // #1178: publish via atomic_fs (ReplaceFileW / MoveFileExW on Windows) —
    // never delete-then-rename (that strips an unlocked previous output when
    // the target is locked / QFile::rename refuses the replace). Durability
    // gate (atomic_fs.h contract): flush the staged bytes before the rename.
    try
    {
        sicnu::geo::atomic_fs::fsyncFile( tempPath.toStdString() );
        sicnu::geo::atomic_fs::publishStagedFile( tempPath.toStdString(), outputPath.toStdString() );
    }
    catch ( const sicnu::geo::GeoError &ex )
    {
        removeIncompleteOutput( tempPath );
        result.errorMessage = QStringLiteral( "Cannot finalize output: %1 (%2)" )
                                .arg( outputPath, QString::fromUtf8( ex.what() ) );
        return result;
    }

    result.ok = true;
    result.totalPixels = totalPixels;
    result.outputPath = outputPath;
    SICNU_LOG_SUCCESS( SicnuLogTags::Segmentation,
                       QStringLiteral( "Class raster written: %1 (%2 classified pixels, NoData=0)" )
                         .arg( outputPath )
                         .arg( totalPixels ) );
    return result;
}

RsClassRasterResult RsClassRaster::polygonize(
    const QString &classRasterPath,
    const QString &outputVectorPath,
    const QString &fieldName )
{
    RsClassRasterResult result;

    GDALDatasetH rasterDs = GDALOpen( classRasterPath.toUtf8().constData(), GA_ReadOnly );
    if ( !rasterDs )
    {
        result.errorMessage = QStringLiteral( "polygonize: cannot open %1" ).arg( classRasterPath );
        return result;
    }

    GDALRasterBandH band = GDALGetRasterBand( rasterDs, 1 );
    if ( !band )
    {
        GDALClose( rasterDs );
        result.errorMessage = QStringLiteral( "polygonize: no band 1" );
        return result;
    }

    GDALDriverH drv = GDALGetDriverByName( "ESRI Shapefile" );
    if ( !drv )
    {
        GDALClose( rasterDs );
        result.errorMessage = QStringLiteral( "polygonize: ESRI Shapefile driver missing" );
        return result;
    }

    // Build mask in MEM before touching the filesystem output — MEM failures
    // must not destroy a previous polygonize result (atomic write contract).
    const int w = GDALGetRasterXSize( rasterDs );
    const int h = GDALGetRasterYSize( rasterDs );
    GDALDriverH memDrv = GDALGetDriverByName( "MEM" );
    if ( !memDrv )
    {
        GDALClose( rasterDs );
        result.errorMessage = QStringLiteral( "polygonize: MEM driver unavailable for mask band" );
        return result;
    }

    GDALDatasetH maskDs = GDALCreate( memDrv, "", w, h, 1, GDT_Byte, nullptr );
    if ( !maskDs )
    {
        GDALClose( rasterDs );
        result.errorMessage = QStringLiteral( "polygonize: cannot create mask dataset" );
        return result;
    }

    GDALRasterBandH maskBand = GDALGetRasterBand( maskDs, 1 );
    if ( !maskBand )
    {
        GDALClose( maskDs );
        GDALClose( rasterDs );
        result.errorMessage = QStringLiteral( "polygonize: cannot get mask band" );
        return result;
    }

    QVector<float> classRow( w );
    QVector<quint8> maskRow( w );
    for ( int r = 0; r < h; ++r )
    {
        // Float read works for Byte and UInt16 class rasters.
        if ( GDALRasterIO( band, GF_Read, 0, r, w, 1,
                           classRow.data(), w, 1, GDT_Float32, 0, 0 ) != CE_None )
        {
            GDALClose( maskDs );
            GDALClose( rasterDs );
            result.errorMessage = QStringLiteral( "polygonize: failed reading class raster row %1" )
                                    .arg( r );
            return result;
        }
        for ( int c = 0; c < w; ++c )
            maskRow[c] = classRow[c] > 0.0f ? 255 : 0;
        if ( GDALRasterIO( maskBand, GF_Write, 0, r, w, 1,
                           maskRow.data(), w, 1, GDT_Byte, 0, 0 ) != CE_None )
        {
            GDALClose( maskDs );
            GDALClose( rasterDs );
            result.errorMessage = QStringLiteral( "polygonize: failed writing mask row %1" ).arg( r );
            return result;
        }
    }

    // Preserve extension so OGR treats the stage as a normal dataset and
    // sidecars land at stem.tmp~.dbf (matches atomic_fs::sidecarsFor).
    const QFileInfo outVecFi( outputVectorPath );
    const QString tempVectorPath = outVecFi.absolutePath() + QLatin1Char( '/' )
                                   + outVecFi.completeBaseName()
                                   + QStringLiteral( ".tmp~." ) + outVecFi.suffix();

    GDALDatasetH vecDs = GDALCreate( drv, tempVectorPath.toUtf8().constData(),
                                     0, 0, 0, GDT_Unknown, nullptr );
    if ( !vecDs )
    {
        GDALClose( maskDs );
        GDALClose( rasterDs );
        result.errorMessage = QStringLiteral( "polygonize: cannot create %1" ).arg( outputVectorPath );
        return result;
    }

    OGRSpatialReferenceH srs = nullptr;
    const char *proj = GDALGetProjectionRef( rasterDs );
    if ( proj && proj[0] )
    {
        srs = OSRNewSpatialReference( nullptr );
        if ( OSRSetFromUserInput( srs, proj ) != OGRERR_NONE )
        {
            OSRDestroySpatialReference( srs );
            srs = nullptr;
        }
    }

    OGRLayerH layer = GDALDatasetCreateLayer( vecDs, "classes", srs, wkbPolygon, nullptr );
    if ( srs )
        OSRDestroySpatialReference( srs );

    if ( !layer )
    {
        GDALClose( vecDs );
        GDALClose( maskDs );
        GDALClose( rasterDs );
        removeShapefileWithSidecars( tempVectorPath );
        result.errorMessage = QStringLiteral( "polygonize: CreateLayer failed" );
        return result;
    }

    OGRFieldDefnH field = OGR_Fld_Create( fieldName.toUtf8().constData(), OFTInteger );
    const OGRErr fieldErr = OGR_L_CreateField( layer, field, TRUE );
    OGR_Fld_Destroy( field );

    if ( fieldErr != OGRERR_NONE )
    {
        // Without the class field GDALPolygonize would write to a
        // nonexistent field index 0: polygons with NO class attribution
        // silently exported as success.
        GDALClose( vecDs );
        GDALClose( maskDs );
        GDALClose( rasterDs );
        removeShapefileWithSidecars( tempVectorPath );
        result.errorMessage = QStringLiteral( "polygonize: CreateField '%1' failed" ).arg( fieldName );
        return result;
    }

    const int fieldIndex = 0;
    // 8-connected polygonization: the segmenter labels objects as
    // 8-connected regions (rs_simple_segmenter's connectedComponents), so
    // an object whose pixels touch only diagonally must export as ONE
    // polygon. GDAL's default 4-connectivity split such objects in two and
    // broke raster↔vector object identity (R26-S8).
    char *polygonizeOptions[2] = { const_cast<char *>( "8CONNECTED=8" ), nullptr };
    CPLErrorReset();
    const CPLErr err = GDALPolygonize( band, maskBand, layer, fieldIndex,
                                       polygonizeOptions, nullptr, nullptr );

    GDALClose( maskDs );
    GDALClose( vecDs );
    GDALClose( rasterDs );

    // EN-30-F04: the shapefile driver buffers writes — a disk-full/quota
    // failure can surface only at the flush during GDALClose while
    // GDALPolygonize itself reported success. The error state was reset
    // before the call, so a CE_Failure here is the flush error.
    if ( err != CE_None || CPLGetLastErrorType() == CE_Failure )
    {
        removeShapefileWithSidecars( tempVectorPath );
        result.errorMessage = err != CE_None
                                  ? QStringLiteral( "GDALPolygonize failed" )
                                  : QStringLiteral( "vector flush failed on close (disk full/quota?)" );
        return result;
    }

    // #1174: sidecars-first / main-last with .bak rollback. Do NOT delete the
    // previous output first — that destroyed the last good group on failure.
    // Durability gate (atomic_fs.h contract): flush the staged main and every
    // staged sidecar that exists before the group publish (existence-guarded:
    // publishStagedGroup skips missing staged sidecars, and the flush must
    // not narrow that contract).
    try
    {
        for ( const std::string &stagedSidecar :
              sicnu::geo::atomic_fs::sidecarsFor( tempVectorPath.toStdString() ) )
        {
            if ( sicnu::geo::atomic_fs::fileExists( stagedSidecar ) )
                sicnu::geo::atomic_fs::fsyncFile( stagedSidecar );
        }
        sicnu::geo::atomic_fs::fsyncFile( tempVectorPath.toStdString() );
        sicnu::geo::atomic_fs::publishStagedGroup( tempVectorPath.toStdString(),
                                                   outputVectorPath.toStdString() );
    }
    catch ( const sicnu::geo::GeoError &ex )
    {
        removeShapefileWithSidecars( tempVectorPath );
        result.errorMessage = QStringLiteral( "polygonize: failed to finalize output %1 (%2)" )
                                .arg( outputVectorPath, QString::fromUtf8( ex.what() ) );
        return result;
    }

    result.ok = true;
    result.outputPath = outputVectorPath;
    return result;
}
