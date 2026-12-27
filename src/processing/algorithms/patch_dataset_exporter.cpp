// patch_dataset_exporter.cpp — GeoTIFF+Mask & MS-COCO exporter for PatchGenerator.
#include "patch_dataset_exporter.h"

#include "operators/algorithms/nodata_utils.h"
#include "data/raster/gdal_dataset_wrapper.h"

#include <gdal_priv.h>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <queue>
#include <vector>

namespace sicnu::processing
{

namespace
{

struct ComponentBox
{
    int classId = 0;
    int minX = 0;
    int minY = 0;
    int maxX = 0;
    int maxY = 0;
    int area = 0;
    int componentLabel = 0;
};

/// 4-connected component extraction on a UInt8/Int32 mask chip for COCO bbox/area/RLE.
std::vector<ComponentBox> extractMaskComponents( const std::vector<int32_t> &mask,
                                                 int width, int height,
                                                 int backgroundClassId,
                                                 std::vector<int32_t> &componentMap )
{
    std::vector<ComponentBox> boxes;
    componentMap.assign( static_cast<size_t>( width ) * height, 0 );
    std::queue<std::pair<int, int>> q;
    static constexpr int dx[4] = { 1, -1, 0, 0 };
    static constexpr int dy[4] = { 0, 0, 1, -1 };
    int nextLabel = 1;

    for ( int y = 0; y < height; ++y )
    {
        for ( int x = 0; x < width; ++x )
        {
            const size_t idx = static_cast<size_t>( y ) * width + x;
            const int32_t cls = mask[idx];
            if ( componentMap[idx] != 0 || cls == backgroundClassId || cls < 0 )
                continue;
            const int label = nextLabel++;
            componentMap[idx] = label;
            ComponentBox box{ cls, x, y, x, y, 0, label };
            q.push( { x, y } );
            while ( !q.empty() )
            {
                const auto [cx, cy] = q.front();
                q.pop();
                ++box.area;
                box.minX = std::min( box.minX, cx );
                box.minY = std::min( box.minY, cy );
                box.maxX = std::max( box.maxX, cx );
                box.maxY = std::max( box.maxY, cy );
                for ( int d = 0; d < 4; ++d )
                {
                    const int nx = cx + dx[d];
                    const int ny = cy + dy[d];
                    if ( nx < 0 || nx >= width || ny < 0 || ny >= height )
                        continue;
                    const size_t nIdx = static_cast<size_t>( ny ) * width + nx;
                    if ( componentMap[nIdx] == 0 && mask[nIdx] == cls )
                    {
                        componentMap[nIdx] = label;
                        q.push( { nx, ny } );
                    }
                }
            }
            boxes.push_back( box );
        }
    }
    return boxes;
}

/// Encodes one connected component into standard MS-COCO uncompressed column-major RLE.
QJsonObject encodeCocoRle( const std::vector<int32_t> &componentMap,
                           int width, int height, int targetLabel )
{
    QJsonArray counts;
    int run = 0;
    bool cur = false; // COCO RLE always starts with a background (0) run
    for ( int x = 0; x < width; ++x )
    {
        for ( int y = 0; y < height; ++y )
        {
            const bool fg = ( componentMap[static_cast<size_t>( y ) * width + x] == targetLabel );
            if ( fg == cur )
            {
                ++run;
            }
            else
            {
                counts.append( run );
                run = 1;
                cur = fg;
            }
        }
    }
    counts.append( run );

    QJsonArray size;
    size.append( height );
    size.append( width );

    QJsonObject rle;
    rle.insert( QStringLiteral( "counts" ), counts );
    rle.insert( QStringLiteral( "size" ), size );
    return rle;
}

bool readWindowFloat( const GdalDatasetWrapper &ds, int band,
                      int colOff, int rowOff, int winW, int winH,
                      float padValue, std::vector<float> &out )
{
    out.assign( static_cast<size_t>( winW ) * winH, padValue );
    const int srcW = ds.width();
    const int srcH = ds.height();
    const int x0 = std::max( 0, colOff );
    const int y0 = std::max( 0, rowOff );
    const int x1 = std::min( srcW, colOff + winW );
    const int y1 = std::min( srcH, rowOff + winH );
    if ( x1 <= x0 || y1 <= y0 )
        return true;

    const int readW = x1 - x0;
    const int readH = y1 - y0;
    std::vector<float> sub( static_cast<size_t>( readW ) * readH, padValue );
    if ( !ds.readBandWindow( band, x0, y0, readW, readH, sub.data() ) )
        return false;

    const float sentinel = sicnu::rs::bandNoDataSentinel( ds, band );
    const int dstX0 = x0 - colOff;
    const int dstY0 = y0 - rowOff;
    for ( int r = 0; r < readH; ++r )
    {
        for ( int c = 0; c < readW; ++c )
        {
            const float v = sub[static_cast<size_t>( r ) * readW + c];
            out[static_cast<size_t>( dstY0 + r ) * winW + ( dstX0 + c )] =
                sicnu::rs::isNoDataValue( v, sentinel ) ? padValue : v;
        }
    }
    return true;
}

bool writeIntegerMaskGeoTiff( const QString &outputPath, int width, int height,
                              const std::vector<int32_t> &maskInt,
                              const std::array<double, 6> &geoTransform,
                              const QString &projection,
                              QString *errorMessage )
{
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    if ( !driver )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "GTiff driver unavailable" );
        return false;
    }

    int32_t minVal = 0;
    int32_t maxVal = 0;
    for ( int32_t v : maskInt )
    {
        minVal = std::min( minVal, v );
        maxVal = std::max( maxVal, v );
    }

    GDALDataType dtype = GDT_Int32;
    if ( minVal >= 0 && maxVal <= 254 )
        dtype = GDT_Byte;
    else if ( minVal >= 0 && maxVal <= 65534 )
        dtype = GDT_UInt16;

    const QByteArray pathUtf8 = outputPath.toUtf8();
    GDALDataset *ds = driver->Create( pathUtf8.constData(), width, height, 1, dtype, nullptr );
    if ( !ds )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "GDAL Create failed for %1" ).arg( outputPath );
        return false;
    }

    double gt[6] = { geoTransform[0], geoTransform[1], geoTransform[2],
                     geoTransform[3], geoTransform[4], geoTransform[5] };
    ds->SetGeoTransform( gt );
    if ( !projection.isEmpty() )
    {
        const QByteArray wkt = projection.toUtf8();
        ds->SetProjection( wkt.constData() );
    }

    GDALRasterBand *band = ds->GetRasterBand( 1 );
    CPLErr err = CE_Failure;
    if ( dtype == GDT_Byte )
    {
        std::vector<uint8_t> buf( maskInt.size() );
        for ( size_t i = 0; i < maskInt.size(); ++i )
            buf[i] = static_cast<uint8_t>( maskInt[i] );
        band->SetNoDataValue( 255.0 );
        err = band->RasterIO( GF_Write, 0, 0, width, height, buf.data(), width, height, GDT_Byte, 0, 0 );
    }
    else if ( dtype == GDT_UInt16 )
    {
        std::vector<uint16_t> buf( maskInt.size() );
        for ( size_t i = 0; i < maskInt.size(); ++i )
            buf[i] = static_cast<uint16_t>( maskInt[i] );
        band->SetNoDataValue( 65535.0 );
        err = band->RasterIO( GF_Write, 0, 0, width, height, buf.data(), width, height, GDT_UInt16, 0, 0 );
    }
    else
    {
        err = band->RasterIO( GF_Write, 0, 0, width, height,
                              const_cast<int32_t *>( maskInt.data() ), width, height, GDT_Int32, 0, 0 );
    }

    GDALClose( ds );
    if ( err != CE_None )
    {
        if ( errorMessage )
            *errorMessage = QStringLiteral( "GDAL RasterIO write failed for %1" ).arg( outputPath );
        return false;
    }
    return true;
}

} // namespace

PatchExportReport PatchDatasetExporter::exportPatches(
    const QVector<sicnu::dataset::GeneratedPatch> &patches,
    const PatchExportOptions &options )
{
    PatchExportReport report;
    if ( options.sourceRasterPath.isEmpty() || options.outputDir.isEmpty() )
    {
        report.warnings.append( QStringLiteral( "sourceRasterPath and outputDir are required" ) );
        return report;
    }

    ensureGdalInit();
    GdalDatasetWrapper srcDs;
    if ( !srcDs.open( options.sourceRasterPath ) )
    {
        report.warnings.append(
            QStringLiteral( "cannot open source raster: %1" ).arg( options.sourceRasterPath ) );
        return report;
    }

    const bool hasMask = !options.maskRasterPath.isEmpty();
    GdalDatasetWrapper maskDs;
    if ( hasMask && !maskDs.open( options.maskRasterPath ) )
    {
        report.warnings.append(
            QStringLiteral( "cannot open mask raster: %1" ).arg( options.maskRasterPath ) );
        return report;
    }

    QDir rootDir( options.outputDir );
    if ( !rootDir.mkpath( QStringLiteral( "images" ) ) ||
         ( hasMask && options.exportMaskChips && !rootDir.mkpath( QStringLiteral( "masks" ) ) ) ||
         ( options.exportCocoJson && !rootDir.mkpath( QStringLiteral( "annotations" ) ) ) )
    {
        report.warnings.append(
            QStringLiteral( "cannot create export directories under %1" ).arg( options.outputDir ) );
        return report;
    }
    report.outputDir = rootDir.absolutePath();

    const int bandCount = srcDs.bandCount();
    const std::array<double, 6> srcGt = srcDs.geoTransform();
    const QString crsWkt = srcDs.projection();

    QJsonArray cocoImages;
    QJsonArray cocoAnnotations;
    std::map<int, QString> discoveredCategories;
    for ( auto it = options.classNames.constBegin(); it != options.classNames.constEnd(); ++it )
        discoveredCategories[it.key()] = it.value();

    int nextImageId = 1;
    int nextAnnotationId = 1;

    for ( const sicnu::dataset::GeneratedPatch &patch : patches )
    {
        if ( patch.dropped )
        {
            ++report.skippedDropped;
            continue;
        }
        const int colOff = static_cast<int>( patch.window.x );
        const int rowOff = static_cast<int>( patch.window.y );
        const int winW = static_cast<int>( patch.window.width );
        const int winH = static_cast<int>( patch.window.height );
        if ( winW <= 0 || winH <= 0 )
        {
            ++report.skippedDropped;
            continue;
        }

        const int imageId = nextImageId++;
        const QString imgRel = QStringLiteral( "images/patch_%1.tif" ).arg( imageId, 6, 10, QLatin1Char( '0' ) );
        const QString imgPath = rootDir.filePath( imgRel );

        std::array<double, 6> chipGt = srcGt;
        chipGt[0] = srcGt[0] + colOff * srcGt[1] + rowOff * srcGt[2];
        chipGt[3] = srcGt[3] + colOff * srcGt[4] + rowOff * srcGt[5];

        // Use IEEE-754 NaN as the Float32 chip NoData sentinel so per-band
        // source NoData values are normalized without ever colliding with valid
        // finite pixels in other bands.
        const float imgNoData = std::numeric_limits<float>::quiet_NaN();

        if ( options.exportGeoTiff )
        {
            std::vector<std::vector<float>> bands( static_cast<size_t>( bandCount ) );
            bool readOk = true;
            for ( int b = 1; b <= bandCount; ++b )
            {
                if ( !readWindowFloat( srcDs, b, colOff, rowOff, winW, winH, imgNoData, bands[b - 1] ) )
                {
                    report.warnings.append(
                        QStringLiteral( "failed reading band %1 for patch %2" ).arg( b ).arg( imageId ) );
                    readOk = false;
                    break;
                }
            }
            if ( !readOk )
                continue;
            QString writeErr;
            if ( !writeGdalOutput( imgPath, winW, winH, bands, chipGt, crsWkt, &writeErr,
                                   static_cast<double>( imgNoData ) ) )
            {
                report.warnings.append(
                    QStringLiteral( "failed writing %1: %2" ).arg( imgPath, writeErr ) );
                continue;
            }
        }
        ++report.exportedPatches;

        QJsonObject imgObj;
        imgObj.insert( QStringLiteral( "id" ), imageId );
        imgObj.insert( QStringLiteral( "file_name" ), imgRel );
        imgObj.insert( QStringLiteral( "width" ), winW );
        imgObj.insert( QStringLiteral( "height" ), winH );
        if ( !patch.groundFootprintWkt.isEmpty() )
            imgObj.insert( QStringLiteral( "geo_footprint_wkt" ), patch.groundFootprintWkt );
        if ( !patch.generatorConfigHash.isEmpty() )
            imgObj.insert( QStringLiteral( "generator_config_hash" ), patch.generatorConfigHash );
        cocoImages.append( imgObj );

        if ( hasMask )
        {
            std::vector<float> maskFloat;
            if ( !readWindowFloat( maskDs, 1, colOff, rowOff, winW, winH,
                                   static_cast<float>( options.backgroundClassId ), maskFloat ) )
            {
                report.warnings.append(
                    QStringLiteral( "failed reading mask window for patch %1" ).arg( imageId ) );
                continue;
            }
            std::vector<int32_t> maskInt( maskFloat.size(), options.backgroundClassId );
            for ( size_t i = 0; i < maskFloat.size(); ++i )
            {
                maskInt[i] = std::isfinite( maskFloat[i] )
                                 ? static_cast<int32_t>( std::llround( maskFloat[i] ) )
                                 : options.backgroundClassId;
            }
            if ( options.exportMaskChips )
            {
                const QString maskRel =
                    QStringLiteral( "masks/patch_%1_mask.tif" ).arg( imageId, 6, 10, QLatin1Char( '0' ) );
                const QString maskPath = rootDir.filePath( maskRel );
                QString writeErr;
                if ( !writeIntegerMaskGeoTiff( maskPath, winW, winH, maskInt, chipGt, crsWkt, &writeErr ) )
                {
                    report.warnings.append(
                        QStringLiteral( "failed writing mask %1: %2" ).arg( maskPath, writeErr ) );
                }
                else
                {
                    ++report.exportedMasks;
                }
            }
            if ( options.exportCocoJson )
            {
                std::vector<int32_t> componentMap;
                const auto boxes =
                    extractMaskComponents( maskInt, winW, winH, options.backgroundClassId, componentMap );
                for ( const ComponentBox &box : boxes )
                {
                    if ( discoveredCategories.find( box.classId ) == discoveredCategories.end() )
                        discoveredCategories[box.classId] =
                            QStringLiteral( "class_%1" ).arg( box.classId );
                    const int bw = box.maxX - box.minX + 1;
                    const int bh = box.maxY - box.minY + 1;
                    QJsonArray bbox;
                    bbox.append( box.minX );
                    bbox.append( box.minY );
                    bbox.append( bw );
                    bbox.append( bh );

                    const QJsonObject rle = encodeCocoRle( componentMap, winW, winH, box.componentLabel );

                    QJsonObject ann;
                    ann.insert( QStringLiteral( "id" ), nextAnnotationId++ );
                    ann.insert( QStringLiteral( "image_id" ), imageId );
                    ann.insert( QStringLiteral( "category_id" ), box.classId );
                    ann.insert( QStringLiteral( "bbox" ), bbox );
                    ann.insert( QStringLiteral( "area" ), box.area );
                    ann.insert( QStringLiteral( "iscrowd" ), 0 );
                    ann.insert( QStringLiteral( "segmentation" ), rle );
                    cocoAnnotations.append( ann );
                    ++report.cocoAnnotations;
                }
            }
        }
    }

    if ( options.exportCocoJson )
    {
        QJsonArray cocoCategories;
        for ( const auto &[catId, catName] : discoveredCategories )
        {
            QJsonObject cat;
            cat.insert( QStringLiteral( "id" ), catId );
            cat.insert( QStringLiteral( "name" ), catName );
            cat.insert( QStringLiteral( "supercategory" ), QStringLiteral( "remote_sensing" ) );
            cocoCategories.append( cat );
        }
        QJsonObject info;
        info.insert( QStringLiteral( "description" ), options.datasetDescription );
        info.insert( QStringLiteral( "version" ), QStringLiteral( "1.0" ) );

        QJsonObject coco;
        coco.insert( QStringLiteral( "info" ), info );
        coco.insert( QStringLiteral( "licenses" ), QJsonArray() );
        coco.insert( QStringLiteral( "images" ), cocoImages );
        coco.insert( QStringLiteral( "annotations" ), cocoAnnotations );
        coco.insert( QStringLiteral( "categories" ), cocoCategories );

        const QString cocoPath = rootDir.filePath( QStringLiteral( "annotations/instances.json" ) );
        QFile outFile( cocoPath );
        if ( !outFile.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
        {
            report.warnings.append( QStringLiteral( "cannot write COCO JSON: %1" ).arg( cocoPath ) );
        }
        else
        {
            const QByteArray payload = QJsonDocument( coco ).toJson( QJsonDocument::Indented );
            if ( outFile.write( payload ) != payload.size() || !outFile.flush() )
                report.warnings.append( QStringLiteral( "short write on COCO JSON: %1" ).arg( cocoPath ) );
            else
                report.cocoJsonPath = cocoPath;
        }
    }

    report.ok = report.warnings.isEmpty();
    return report;
}

} // namespace sicnu::processing
