/***************************************************************************
 * rs_terrain_analysis_operator.cpp  —  Terrain analysis RSOperator
 ***************************************************************************/
#include "rs_terrain_analysis_operator.h"

#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "processing/algorithms/terrain_analysis.h"
#include "processing/algorithms/math_utils.h"
#include "processing/gdal/gdal_block_stream.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "processing/gdal/gdal_multiband_block_stream.h"

#include <QString>

#include <ogr_spatialref.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace sicnu::operators::rs {

using namespace params;

namespace {

const std::vector<std::string> s_products = {
    "slope", "aspect", "hillshade", "roughness", "tri", "tpi",
    "curvature_profile", "curvature_plan", "curvature_total",
    "hillshade_multidirectional", "local_relief"
};

TerrainAnalysis::Grid terrainGrid(const GdalDatasetWrapper &ds, const Json::Value &params) {
    const bool overrideSize = params.isMember("cellSize") && params["cellSize"].isNumeric();
    const float cellSize = overrideSize ? static_cast<float>(params["cellSize"].asDouble()) : 30.0f;
    if (!std::isfinite(cellSize) || cellSize <= 0.0f)
        throw RSOperatorError(ErrorCode::InvalidParameter, "cellSize must be finite and positive");

    const auto gt = ds.geoTransform();
    if (!ds.hasGeoTransform()) {
        // Keep the historical pixel-space scale for ungeoreferenced rasters.
        const float pixelSize = !overrideSize && std::abs(gt[1]) > 1e-7
                                ? static_cast<float>(std::abs(gt[1])) : cellSize;
        return {pixelSize, pixelSize};
    }
    if (overrideSize && gt[1] > 0 && gt[5] < 0 && gt[2] == 0 && gt[4] == 0)
        return {cellSize, cellSize};
    double colEast = gt[1], colSouth = -gt[4];
    double rowEast = gt[2], rowSouth = -gt[5];
    OGRSpatialReference crs;
    const auto wkt = ds.projection().toUtf8();
    if (!wkt.isEmpty() && crs.importFromWkt(wkt.constData()) == OGRERR_NONE && crs.IsGeographic()) {
        const double latitude = MathUtils::sceneCentreLatitudeDeg(gt, ds.height())
                                + gt[4] * (ds.width() / 2.0);
        const auto arc = MathUtils::wgs84ArcAtLatitudeDeg(latitude);
        colEast *= arc.perDegLon;
        rowEast *= arc.perDegLon;
        colSouth *= arc.perDegLat;
        rowSouth *= arc.perDegLat;
    }

    const double colLength = std::hypot(colEast, colSouth);
    const double rowLength = std::hypot(rowEast, rowSouth);
    if (!(colLength > 0.0) || !(rowLength > 0.0))
        throw RSOperatorError(ErrorCode::InvalidInputData, "DEM geotransform has a zero-length pixel axis");
    colEast /= colLength;
    colSouth /= colLength;
    rowEast /= rowLength;
    rowSouth /= rowLength;
    const double det = colEast * rowSouth - rowEast * colSouth;
    if (!std::isfinite(det) || std::abs(det) <= 1e-12)
        throw RSOperatorError(ErrorCode::InvalidInputData, "DEM geotransform has singular pixel axes");

    return {overrideSize ? cellSize : static_cast<float>(colLength),
            overrideSize ? cellSize : static_cast<float>(rowLength),
            rowSouth / det, -colSouth / det, -rowEast / det, colEast / det};
}

} // anonymous namespace

Json::Value RsTerrainAnalysisOperator::schema() const {
    using namespace schema;
    Json::Value props(Json::objectValue);
    props["input"] = makeRasterParam("input", "Input DEM raster");
    props["output"] = makeOutputParam("output", "Output terrain product raster", "tif");
    props["product"] = makeEnumParam("product", "Terrain product to compute", s_products, "slope");
    props["cellSize"] = makeNumberParam("cellSize", "Pixel size in map units", 30.0);
    props["zFactor"] = makeNumberParam("zFactor", "Vertical unit scaling: elevation-to-horizontal-unit ratio (1.0 = same unit; 0.3048 for a DEM in feet, 100.0 for centimetres)", 1.0);
    props["nodata"] = makeNumberParam("nodata", "DEM no-data value", -9999.0);
    props["sunAzimuth"] = makeNumberParam("sunAzimuth", "Sun azimuth for hillshade (degrees)", 315.0);
    props["sunElevation"] = makeNumberParam("sunElevation", "Sun elevation for hillshade (degrees)", 45.0);

    Json::Value outputs(Json::objectValue);
    outputs["output"] = makeRasterParam("output", "Output raster path");
    outputs["product"] = makeStringParam("product", "Computed product", "");
    outputs["width"] = makeIntegerParam("width", "Output width", 0);
    outputs["height"] = makeIntegerParam("height", "Output height", 0);

    Json::Value root = makeRootSchema(displayName(), description(), props, outputs);
    root["required"] = makeRequired({"input", "output", "product"});
    return root;
}

Json::Value RsTerrainAnalysisOperator::metadata() const {
    Json::Value meta(Json::objectValue);
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append("terrain");
    meta["tags"].append("dem");
    meta["tags"].append("slope");
    meta["tags"].append("hillshade");
    meta["purpose"] = "Derive terrain parameters from elevation data.";
    meta["workflowHints"].append("Use slope/aspect for landform classification; hillshade for visualization.");
    return meta;
}

Json::Value RsTerrainAnalysisOperator::executionEstimate() const
{
    // Streaming: the DEM is processed in 2048x2048 halo-1 tiles through
    // GdalBlockStream and written via GdalStreamingOutput; peak RAM is two
    // tile buffers (DEM + product) plus fixed overhead.
    Json::Value est(Json::objectValue);
    est["tileWidth"] = 2048;
    est["tileHeight"] = 2048;
    est["estimatedRamBytes"] = 37748736; // 2 x 2048x2048 Float32 buffers + 4 MiB fixed
    return est;
}

Json::Value RsTerrainAnalysisOperator::run(const Json::Value& params,
                                           RSOperatorContext& context) {
    if (!params.isObject()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "Operator parameters must be a JSON object");
    }

    const std::string inputPath = requireString(params, "input");
    const std::string outputPath = requireString(params, "output");
    const std::string product = getEnum(params, "product", s_products, "slope");

    if (!fileExists(inputPath)) {
        throw RSOperatorError(ErrorCode::FileNotFound,
                              "Input DEM not found: " + inputPath);
    }

    const float sunAzimuth = static_cast<float>(getDouble(params, "sunAzimuth", 315.0));
    const float sunElevation = static_cast<float>(getDouble(params, "sunElevation", 45.0));

    // #700: vertical unit scaling. The kernels assume elevation shares the
    // horizontal cell-size unit (metres after the geographic-DEM
    // conversion), so a feet DEM silently produced ~3.28x slope errors.
    // zFactor converts elevation into the horizontal unit (0.3048 for feet,
    // 100.0 for centimetres); 1.0 keeps the historical behaviour.
    float zFactor = 1.0f;
    if (params.isMember("zFactor") && params["zFactor"].isNumeric()) {
        zFactor = static_cast<float>(params["zFactor"].asDouble());
        if (!std::isfinite(zFactor) || zFactor <= 0.0f) {
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "zFactor must be a finite positive number");
        }
    }

    ensureGdalInit();

    GdalDatasetWrapper ds;
    if (!ds.open(QString::fromStdString(inputPath))) {
        throw RSOperatorError(ErrorCode::GdalError,
                              "Failed to open input DEM: " + inputPath);
    }

    // Elevation-only neighbourhood statistics do not depend on a grid metric.
    const bool needsGrid = product != "roughness" && product != "tri"
                           && product != "tpi" && product != "local_relief";
    const auto grid = needsGrid ? terrainGrid(ds, params) : TerrainAnalysis::Grid{1, 1};
    // Keep a declared input sentinel for output when the result can represent it
    // unambiguously. Kernels always use NaN so a valid result equal to the input
    // sentinel (or a valid elevation scaled onto it) stays distinguishable.
    constexpr float computeNodata = std::numeric_limits<float>::quiet_NaN();
    bool hasNodata = false;
    double declaredNodata = ds.bandNoDataValue(1, &hasNodata);
    if (params.isMember("nodata") && params["nodata"].isNumeric()) {
        declaredNodata = params["nodata"].asDouble();
        hasNodata = true;
    }
    const float inputNodata = hasNodata ? static_cast<float>(declaredNodata) : computeNodata;
    float outputNodata = std::isfinite(inputNodata) ? inputNodata : computeNodata;

    const int width = ds.width();
    const int height = ds.height();

    context.logInfo("Computing " + product + " from " + inputPath + " (zFactor=" + std::to_string(zFactor) + ")");
    if (needsGrid)
        context.logInfo("Pixel axis lengths: x=" + std::to_string(grid.cellSizeX)
                        + ", y=" + std::to_string(grid.cellSizeY));
    context.reportProgress(0.2, "Reading DEM");

    // The terrain kernels are 3x3-window computations, so the DEM is streamed
    // in 2048x2048 tiles with a 1-pixel halo (GdalBlockStream) and the product
    // is written tile-by-tile (GdalStreamingOutput). Neither the DEM band nor
    // the product band is ever materialized whole.
    constexpr int kTileDim = 2048;
    constexpr int kHalo = 1;

    auto runKernel = [&](const float* demTile, float* productTile, int tileW, int tileH) {
        if (product == "slope") {
            return TerrainAnalysis::slope(demTile, productTile, tileW, tileH, grid, computeNodata);
        } else if (product == "aspect") {
            return TerrainAnalysis::aspect(demTile, productTile, tileW, tileH, grid, computeNodata);
        } else if (product == "hillshade") {
            return TerrainAnalysis::hillshade(demTile, productTile, tileW, tileH, grid, computeNodata,
                                              sunAzimuth, sunElevation);
        } else if (product == "roughness") {
            return TerrainAnalysis::roughness(demTile, productTile, tileW, tileH, computeNodata);
        } else if (product == "tri") {
            return TerrainAnalysis::tri(demTile, productTile, tileW, tileH, computeNodata);
        } else if (product == "tpi") {
            return TerrainAnalysis::tpi(demTile, productTile, tileW, tileH, computeNodata);
        } else if (product == "curvature_profile") {
            return TerrainAnalysis::curvatureProfile(demTile, productTile, tileW, tileH, grid, computeNodata);
        } else if (product == "curvature_plan") {
            return TerrainAnalysis::curvaturePlan(demTile, productTile, tileW, tileH, grid, computeNodata);
        } else if (product == "curvature_total") {
            return TerrainAnalysis::curvatureTotal(demTile, productTile, tileW, tileH, grid, computeNodata);
        } else if (product == "hillshade_multidirectional") {
            return TerrainAnalysis::hillshadeMultidirectional(demTile, productTile, tileW, tileH, grid, computeNodata,
                                                              sunElevation);
        } else if (product == "local_relief") {
            return TerrainAnalysis::localRelief(demTile, productTile, tileW, tileH, computeNodata);
        }
        return false;
    };

    GdalStreamingOutput out(QString::fromStdString(outputPath), width, height, 1,
                            GDT_Float32, ds.geoTransform(), ds.projection());
    if (!out.isOpen()) {
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              "Failed to create output raster: " + outputPath);
    }
    GdalBlockStream stream(ds, 1, kTileDim, kTileDim, kHalo);

    const size_t bufPixels = static_cast<size_t>(kTileDim + 2 * kHalo) * (kTileDim + 2 * kHalo);
    std::vector<float> demBuf(bufPixels);
    std::vector<float> productBuf(bufPixels);
    std::vector<float> coreBuf(static_cast<size_t>(kTileDim) * kTileDim);

    context.reportProgress(0.5, "Computing " + product);

    bool retryWithNaN = false;
    auto processTile = [&](const GdalBlockStream::Tile& tile, const float* pixels) {
        context.throwIfCancelled();

        const int bufW = tile.bufferWidth;
        const int bufH = tile.bufferHeight;
        const size_t bufN = static_cast<size_t>(bufW) * bufH;
        for (size_t i = 0; i < bufN; ++i) {
            const float v = pixels[i];
            demBuf[i] = !std::isfinite(v) || v == inputNodata ? computeNodata : v * zFactor;
        }

        // Full-frame kernels read out-of-bounds neighbors as nodata
        // (TerrainAnalysis::getCell). The stream's replicate-filled
        // clamped margins are reset to the compute nodata so the kernels
        // see exactly the same 3x3 window contents at raster edges as the
        // full-frame call did (== + isnan semantics unchanged).
        const int readX = std::max(0, tile.xOffset - kHalo);
        const int readY = std::max(0, tile.yOffset - kHalo);
        const int readW = std::min(width, tile.xOffset + tile.width + kHalo) - readX;
        const int readH = std::min(height, tile.yOffset + tile.height + kHalo) - readY;
        const int dstX = (tile.xOffset - kHalo < 0) ? (kHalo - tile.xOffset) : 0;
        const int dstY = (tile.yOffset - kHalo < 0) ? (kHalo - tile.yOffset) : 0;
        for (int r = 0; r < bufH; ++r) {
            for (int c = 0; c < bufW; ++c) {
                if (c < dstX || c >= dstX + readW || r < dstY || r >= dstY + readH) {
                    demBuf[static_cast<size_t>(r) * bufW + c] = computeNodata;
                }
            }
        }

        if (!runKernel(demBuf.data(), productBuf.data(), bufW, bufH)) {
            out.abandon();
            throw RSOperatorError(ErrorCode::ComputationError,
                                  "Terrain analysis computation failed");
        }

        // Core pixels always sit at (kHalo, kHalo) in the haloed buffer.
        for (int r = 0; r < tile.height; ++r) {
            std::copy_n(productBuf.data() + static_cast<size_t>(r + kHalo) * bufW + kHalo,
                        tile.width,
                        coreBuf.data() + static_cast<size_t>(r) * tile.width);
        }
        if (std::isfinite(outputNodata)) {
            const auto end = coreBuf.begin() + static_cast<size_t>(tile.width) * tile.height;
            for (auto it = coreBuf.begin(); it != end; ++it) {
                if (*it == outputNodata) {
                    // An earlier tile may already contain missing samples encoded
                    // with this value. Rewrite from the start with NaN throughout.
                    retryWithNaN = true;
                    return false;
                }
                if (!std::isfinite(*it))
                    *it = outputNodata;
            }
        }
        if (!out.writeTile(1, tile, coreBuf.data())) {
            out.abandon();
            throw RSOperatorError(ErrorCode::GdalError,
                                  "Failed to write tile of output raster: " + outputPath);
        }

        context.reportProgress(0.25 + 0.45 * (static_cast<double>(tile.index) + 1) / tile.totalTiles,
                               "Computing " + product);
        return true;
    };
    bool complete = false;
    try {
        complete = stream.forEach(processTile);
        if (retryWithNaN) {
            outputNodata = computeNodata;
            complete = stream.forEach(processTile);
        }
    } catch (...) {
        out.abandon(); // destructor closes and removes the partial output
        throw;
    }
    if (!complete) {
        out.abandon();
        throw RSOperatorError(ErrorCode::GdalError,
                              "Failed to read DEM band 1");
    }

    if (hasNodata && !out.setNoDataValue(outputNodata)) {
        out.abandon();
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              "Failed to declare NoData on output raster: " + outputPath);
    }
    context.throwIfCancelled();
    context.reportProgress(0.8, "Writing output raster");

    QString errorMessage;
    if (!out.closeWithError(&errorMessage)) {
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              "Failed to write output raster: " + errorMessage.toStdString());
    }

    ds.close();

    context.reportProgress(1.0, product + " complete");

    Json::Value result(Json::objectValue);
    result["output"] = outputPath;
    result["product"] = product;
    result["width"] = width;
    result["height"] = height;
    return result;
}

} // namespace sicnu::operators::rs
