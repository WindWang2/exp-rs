// patch_dataset_exporter.h — Physical GeoTIFF+Mask & MS-COCO exporter for
// sicnu::dataset::PatchGenerator outputs.
//
// sicnu::dataset::PatchGenerator stays strictly GDAL-free (producing window
// specs + provenance). This exporter lives in sicnu_processing and materializes
// those GeneratedPatch specs into ready-to-train deep-learning datasets:
//   - images/patch_<id>.tif        (multi-band Float32 GeoTIFF with exact geotransform & CRS)
//   - masks/patch_<id>_mask.tif    (optional UInt8/Int32 GeoTIFF mask chip)
//   - annotations/instances.json   (MS-COCO schema: info/images/categories/annotations)
#pragma once

#include "dataset/patch_generator.h"

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

namespace sicnu::processing
{

struct PatchExportOptions
{
    QString sourceRasterPath;
    QString maskRasterPath;        ///< optional label raster (same grid as sourceRasterPath)
    QString outputDir;
    bool exportGeoTiff = true;
    bool exportMaskChips = true;   ///< active when maskRasterPath is non-empty
    bool exportCocoJson = true;
    int backgroundClassId = 0;     ///< ignored when extracting COCO instances from masks
    QMap<int, QString> classNames; ///< optional category id -> name map for COCO
    QString datasetDescription = QStringLiteral( "SICNU GEO RS exported patch dataset" );
};

struct PatchExportReport
{
    bool ok = false;
    QString outputDir;
    QString cocoJsonPath;
    int exportedPatches = 0;
    int skippedDropped = 0;
    int exportedMasks = 0;
    int cocoAnnotations = 0;
    QStringList warnings;
};

class PatchDatasetExporter
{
  public:
    /// Materializes @p patches (produced by PatchGenerator::generate) into
    /// GeoTIFF chips, optional mask chips, and an MS-COCO instances.json file.
    static PatchExportReport exportPatches(
        const QVector<sicnu::dataset::GeneratedPatch> &patches,
        const PatchExportOptions &options );
};

} // namespace sicnu::processing
