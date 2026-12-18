/***************************************************************************
 * gdal_polygonize_operator.cpp
 ***************************************************************************/
#include "gdal_polygonize_operator.h"
#include "gdal_operator_utils.h"

#include "operators/framework/rs_schema.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <QFile>
#include <QFileInfo>
#include <QString>

#include <gdal.h>
#include <gdal_alg.h>
#include <ogr_api.h>
#include <ogr_srs_api.h>
#include <cpl_string.h>

#include <cmath>

#include "geospatial/util/atomic_fs.h"

namespace sicnu::operators::gdal {

namespace {

std::string vectorDriverName(const std::string& path) {
    const QString p = QString::fromStdString(path).toLower();
    if (p.endsWith(QLatin1String(".gpkg")))
        return "GPKG";
    if (p.endsWith(QLatin1String(".geojson")) || p.endsWith(QLatin1String(".json")))
        return "GeoJSON";
    return "ESRI Shapefile";
}

} // namespace

Json::Value GdalPolygonizeOperator::schema() const {
    using namespace schema;
    using namespace util;
    Json::Value props(Json::objectValue);
    props["input"] = makeRasterParam("input", "Single-band label or class raster");
    props["output"] = makeOutputParam("output", "Output polygon vector (.shp/.gpkg)", "shp");
    props["band"] = makeIntegerParam("band", "1-based band index", 1);
    props["field"] = makeStringParam("field", "Attribute field for pixel values", "DN");
    props["connected8"] = makeBooleanParam("connected8", "Use 8-connected components", true);

    Json::Value outputs(Json::objectValue);
    outputs["output"] = makeOutputParam("output", "Polygon dataset", "shp");
    outputs["features"] = makeIntegerParam("features", "Polygon feature count", 0);

    Json::Value root = makeRootSchema("gdal:polygonize", description(), props, outputs);
    root["required"] = makeRequired({"input", "output"});
    return root;
}

Json::Value GdalPolygonizeOperator::metadata() const {
    Json::Value meta(Json::objectValue);
    meta["group"] = group();
    meta["provider"] = "gdal";
    meta["tags"] = Json::Value(Json::arrayValue);
    meta["tags"].append("polygonize");
    meta["tags"].append("vectorize");
    meta["tags"].append("segments");
    meta["task"] = "vectorization";
    meta["notes"] = "Raster-to-vector conversion for segmentation maps and classified rasters. Typical workflow tail: segmentation or classification -> polygonize -> area filtering.";
    meta["gpu"] = false;
    meta["purpose"] = "Export class maps or segment labels as polygon vectors";
    meta["useCases"] = Json::Value(Json::arrayValue);
    meta["useCases"].append("Vectorize OBIA segment labels for map production");
    meta["useCases"].append("Export supervised classification results as shapefile");
    return meta;
}

Json::Value GdalPolygonizeOperator::run(const Json::Value& params,
                                        RSOperatorContext& context) {
    using namespace util;

    const std::string inputPath = requireString(params, "input");
    const std::string outputPath = requireString(params, "output");
    const int band = getInt(params, "band", 1);
    const std::string fieldName = getString(params, "field", "DN");
    const bool connected8 = getBool(params, "connected8", true);

    if (!fileExists(inputPath)) {
        throw RSOperatorError(ErrorCode::FileNotFound, "Input not found: " + inputPath);
    }

    ensureGdalInit();
    GDALAllRegister();
    OGRRegisterAll();

    GDALDatasetH srcDs = GDALOpen(inputPath.c_str(), GA_ReadOnly);
    if (!srcDs) {
        throw RSOperatorError(ErrorCode::GdalError, "Failed to open raster: " + inputPath);
    }

    const int bandCount = GDALGetRasterCount(srcDs);
    if (band < 1 || band > bandCount) {
        GDALClose(srcDs);
        throw RSOperatorError(ErrorCode::InvalidParameter, "Band out of range");
    }

    GDALRasterBandH srcBand = GDALGetRasterBand(srcDs, band);
    if (!srcBand) {
        GDALClose(srcDs);
        throw RSOperatorError(ErrorCode::GdalError, "Failed to get band");
    }

    context.reportProgress(0.1, "Creating output vector");

    // Stage beside the target on EVERY run, not only overwrite runs. A first
    // creation can fail or be cancelled too, and a partial shapefile group at
    // the caller's path is indistinguishable from a complete product until it
    // is opened. reservedStagedPathFor keeps the driver-visible extension and
    // the publish on one volume.
    const std::string workPath = sicnu::geo::atomic_fs::reservedStagedPathFor(outputPath);

    auto removeVectorFiles = [](const QString &mainPath) {
        QFileInfo fi(mainPath);
        QFile::remove(mainPath);
        if (fi.suffix().toLower() == QLatin1String("shp")) {
            const QString base = fi.path() + QLatin1Char('/') + fi.completeBaseName();
            QFile::remove(base + QStringLiteral(".dbf"));
            QFile::remove(base + QStringLiteral(".shx"));
            QFile::remove(base + QStringLiteral(".prj"));
            QFile::remove(base + QStringLiteral(".cpg"));
        }
    };

    const std::string driverName = vectorDriverName(outputPath);
    GDALDriverH drv = GDALGetDriverByName(driverName.c_str());
    if (!drv) {
        GDALClose(srcDs);
        throw RSOperatorError(ErrorCode::GdalError, "Vector driver not available: " + driverName);
    }

    GDALDatasetH dstDs = GDALCreate(drv, workPath.c_str(), 0, 0, 0, GDT_Unknown, nullptr);
    if (!dstDs) {
        GDALClose(srcDs);
        throw RSOperatorError(ErrorCode::GdalError, "Failed to create vector: " + workPath);
    }

    // Copy SRS from raster
    const char* proj = GDALGetProjectionRef(srcDs);
    OGRSpatialReferenceH srs = nullptr;
    if (proj && proj[0] != '\0') {
        srs = OSRNewSpatialReference(nullptr);
        if (OSRSetFromUserInput(srs, proj) != OGRERR_NONE) {
            OSRDestroySpatialReference(srs);
            srs = nullptr;
        }
    }

    OGRLayerH layer = GDALDatasetCreateLayer(dstDs, "polygons", srs, wkbPolygon, nullptr);
    if (srs)
        OSRDestroySpatialReference(srs);
    if (!layer) {
        GDALClose(dstDs);
        GDALClose(srcDs);
        if (workPath != outputPath) removeVectorFiles(QString::fromStdString(workPath));
        throw RSOperatorError(ErrorCode::GdalError, "Failed to create layer");
    }

    OGRFieldDefnH field = OGR_Fld_Create(fieldName.c_str(), OFTInteger64);
    if (OGR_L_CreateField(layer, field, TRUE) != OGRERR_NONE) {
        OGR_Fld_Destroy(field);
        GDALClose(dstDs);
        GDALClose(srcDs);
        if (workPath != outputPath) removeVectorFiles(QString::fromStdString(workPath));
        throw RSOperatorError(ErrorCode::GdalError, "Failed to create attribute field");
    }
    OGR_Fld_Destroy(field);

    char** papszOptions = nullptr;
    if (connected8)
        papszOptions = CSLSetNameValue(papszOptions, "8CONNECTED", "8");

    context.reportProgress(0.3, "Running GDALPolygonize");
    try {
        context.throwIfCancelled();
    } catch (...) {
        CSLDestroy(papszOptions);
        GDALClose(dstDs);
        GDALClose(srcDs);
        if (workPath != outputPath) removeVectorFiles(QString::fromStdString(workPath));
        throw;
    }

    const int fieldIndex = 0;
    const CPLErr err = GDALPolygonize(srcBand, nullptr, layer, fieldIndex, papszOptions,
                                      util::gdalProgressCallback, &context);
    CSLDestroy(papszOptions);

    const GIntBig featureCount = OGR_L_GetFeatureCount(layer, TRUE);

    // GDALClose flushes and invalidates the handle. A failed destination
    // flush must not publish a partial vector; the source is still closed.
    const CPLErr dstCloseErr = GDALClose(dstDs);
    GDALClose(srcDs);

    if (context.isCancelled()) {
        if (workPath != outputPath) removeVectorFiles(QString::fromStdString(workPath));
        throw RSOperatorError(ErrorCode::Cancelled, "GDALPolygonize cancelled");
    }

    if (err != CE_None) {
        if (workPath != outputPath) removeVectorFiles(QString::fromStdString(workPath));
        throw RSOperatorError(ErrorCode::GdalError, "GDALPolygonize failed for: " + inputPath);
    }

    if (dstCloseErr != CE_None) {
        if (workPath != outputPath) removeVectorFiles(QString::fromStdString(workPath));
        throw RSOperatorError(ErrorCode::GdalError,
                              "Failed to close polygonize output: " + workPath);
    }

    if (workPath != outputPath) {
        // #1174: sidecars-first / main-last with .bak rollback — do NOT delete
        // the previous output before publish (the old delete-then-rename path
        // destroyed the last good group on rename failure).
        try {
            // Durability gate (atomic_fs.h contract): flush the staged main
            // and every staged sidecar that exists before the group publish
            // (existence-guarded: publishStagedGroup skips missing sidecars).
            for (const std::string &stagedSidecar : sicnu::geo::atomic_fs::sidecarsFor(workPath)) {
                if (sicnu::geo::atomic_fs::fileExists(stagedSidecar))
                    sicnu::geo::atomic_fs::fsyncFile(stagedSidecar);
            }
            sicnu::geo::atomic_fs::fsyncFile(workPath);
            sicnu::geo::atomic_fs::publishStagedGroup(workPath, outputPath);
        } catch (const sicnu::geo::GeoError &ex) {
            removeVectorFiles(QString::fromStdString(workPath));
            throw RSOperatorError(ErrorCode::GdalError,
                                  std::string("Failed to publish polygonize output to: ") + outputPath
                                      + " (" + ex.what() + ")");
        }
    }

    context.reportProgress(1.0, "Polygonize complete");

    Json::Value result(Json::objectValue);
    result["output"] = outputPath;
    result["features"] = static_cast<Json::Int64>(featureCount);
    result["field"] = fieldName;
    result["driver"] = driverName;
    return result;
}

} // namespace sicnu::operators::gdal
