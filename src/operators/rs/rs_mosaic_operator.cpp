#include "rs_mosaic_operator.h"

#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "operators/framework/resource_estimation.h"
#include "data/raster_grid_compat.h"
#include "data/raster/gdal_dataset_wrapper.h"

#include "geospatial/util/atomic_fs.h"

#include <QFile>
#include <QString>

#include <gdal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace sicnu::operators::rs {

using namespace params;

namespace {

constexpr int kTileSize = 512;

struct RasterTileMeta {
    std::string path;
    int width = 0;
    int height = 0;
    std::array<double, 6> geotransform{};
    QString projection;
    std::vector<float> bandNodata;
    int64_t offsetX = 0;
    int64_t offsetY = 0;
};

struct OutputFileCleaner {
    GdalDatasetWrapper *ds = nullptr;
    QString path;
    bool committed = false;
    OutputFileCleaner() = default;
    OutputFileCleaner(const OutputFileCleaner&) = delete;
    OutputFileCleaner& operator=(const OutputFileCleaner&) = delete;
    ~OutputFileCleaner() {
        if (!committed && !path.isEmpty()) {
            if (ds) {
                ds->close();
            }
            QFile::remove(path);
        }
    }
};

} // namespace

Json::Value RsMosaicOperator::schema() const {
    using namespace schema;
    Json::Value props(Json::objectValue);
    Json::Value inputs = makeStringParam("inputs",
                                         "Array of input raster paths",
                                         "");
    inputs["type"] = "array";
    inputs["items"] = Json::Value(Json::objectValue);
    inputs["items"]["type"] = "string";
    props["inputs"] = inputs;
    props["output"] = makeOutputParam("output", "Output mosaic GeoTIFF", "tif");

    Json::Value outputs(Json::objectValue);
    outputs["output"] = makeOutputParam("output", "Mosaic GeoTIFF", "tif");
    outputs["width"] = makeIntegerParam("width", "Output width", 0);
    outputs["height"] = makeIntegerParam("height", "Output height", 0);
    outputs["inputCount"] = makeIntegerParam("inputCount", "Number of inputs mosaicked", 0);

    Json::Value root = makeRootSchema(displayName(), description(), props, outputs);
    root["required"] = makeRequired({"inputs", "output"});
    return root;
}

Json::Value RsMosaicOperator::metadata() const {
    Json::Value meta(Json::objectValue);
    meta["group"] = group();
    meta["provider"] = "rs";
    meta["tags"] = Json::Value(Json::arrayValue);
    meta["tags"].append("mosaic");
    meta["tags"].append("merge");
    meta["tags"].append("composition");
    meta["purpose"] = "Stitch adjacent or overlapping rasters into a single scene";
    meta["limitations"] = "Requires matching CRS and band count across inputs";
    return meta;
}

Json::Value RsMosaicOperator::executionEstimate() const
{
    // Window/tile streaming: working set is bounded by the tile buffers (512x512 floats)
    // independent of the total union mosaic size.
    // 1 output tile buffer (512x512 Float32 = 1MB) + 1 input scratch tile buffer (1MB)
    // + bounded GDAL working set (~2MB). Total ~4MB.
    Json::Value est(Json::objectValue);
    est["tileWidth"] = kTileSize;
    est["tileHeight"] = kTileSize;
    est["estimatedRamBytes"] = 4194304;
    return est;
}

Json::Value RsMosaicOperator::estimateExecution(const Json::Value& params) const
{
    // The mosaic window loop is bounded by the fixed tile geometry; input
    // openness does not change the estimate, so probing every candidate here
    // would be pure admission-time I/O. run() performs the real open/type
    // validation exactly once.
    if (!params.isObject() || !params.isMember("inputs") || !params["inputs"].isArray()
        || params["inputs"].empty())
        return executionEstimate();

    Json::Value est(Json::objectValue);
    est["tileWidth"] = kTileSize;
    est["tileHeight"] = kTileSize;
    est["estimatedRamBytes"] = 4194304;
    est["basis"] = "dynamic";
    return est;
}

Json::Value RsMosaicOperator::run(const Json::Value& params, RSOperatorContext& context) {
    if (!params.isMember("inputs") || !params["inputs"].isArray() || params["inputs"].empty()) {
        throw RSOperatorError(ErrorCode::MissingRequiredParameter,
                              "Parameter 'inputs' must be a non-empty array of paths");
    }

    const std::string outputPath = requireString(params, "output");
    const Json::Value& inputsJson = params["inputs"];
    const int inputCount = static_cast<int>(inputsJson.size());

    ensureGdalInit();
    context.reportProgress(0.0, "Inspecting " + std::to_string(inputCount) + " inputs");

    std::vector<RasterTileMeta> metaList;
    metaList.reserve(static_cast<size_t>(inputCount));
    std::vector<GdalDatasetWrapper> inputDatasets(static_cast<size_t>(inputCount));

    for (int i = 0; i < inputCount; ++i) {
        if (!inputsJson[i].isString()) {
            throw RSOperatorError(ErrorCode::TypeMismatch,
                                  "inputs[" + std::to_string(i) + "] must be a string path");
        }
        const std::string path = inputsJson[i].asString();
        if (!fileExists(path)) {
            throw RSOperatorError(ErrorCode::FileNotFound, "Input not found: " + path);
        }

        if (!inputDatasets[static_cast<size_t>(i)].open(QString::fromStdString(path))) {
            throw RSOperatorError(ErrorCode::GdalError, "Failed to open: " + path);
        }
        const auto& ds = inputDatasets[static_cast<size_t>(i)];

        RasterTileMeta meta;
        meta.path = path;
        meta.width = ds.width();
        meta.height = ds.height();
        meta.geotransform = ds.geoTransform();
        meta.projection = ds.projection();

        if (meta.width <= 0 || meta.height <= 0) {
            throw RSOperatorError(ErrorCode::InvalidInputData, "Invalid dimensions: " + path);
        }

        const int dsBands = ds.bandCount();
        if (dsBands <= 0) {
            throw RSOperatorError(ErrorCode::InvalidInputData, "Input has no raster bands: " + path);
        }
        if (i > 0 && dsBands != inputDatasets[0].bandCount()) {
            throw RSOperatorError(
                ErrorCode::InvalidInputData,
                "Band count mismatch between " + metaList[0].path + " (" +
                std::to_string(inputDatasets[0].bandCount()) + " bands) and " + path +
                " (" + std::to_string(dsBands) + " bands)");
        }

        meta.bandNodata.resize(static_cast<size_t>(dsBands));
        for (int b = 1; b <= dsBands; ++b) {
            bool hasNodata = false;
            const double nd = ds.bandNoDataValue(b, &hasNodata);
            meta.bandNodata[static_cast<size_t>(b - 1)] = hasNodata ? static_cast<float>(nd)
                                                                    : std::numeric_limits<float>::quiet_NaN();
        }

        metaList.push_back(std::move(meta));
        context.reportProgress(0.05 * (i + 1) / inputCount, "Inspected " + path);
        context.throwIfCancelled();
    }

    const int bandCount = inputDatasets[0].bandCount();

    // CRS consistency
    for (int i = 1; i < inputCount; ++i) {
        if (!sicnu::data::isSameCrs(metaList[static_cast<size_t>(i)].projection, metaList[0].projection)) {
            throw RSOperatorError(ErrorCode::InvalidInputData,
                                  "CRS mismatch between " + metaList[0].path + " and " + metaList[static_cast<size_t>(i)].path);
        }
    }

    // Union extent
    double unionMinX = (std::numeric_limits<double>::max)();
    double unionMinY = (std::numeric_limits<double>::max)();
    double unionMaxX = (std::numeric_limits<double>::lowest)();
    double unionMaxY = (std::numeric_limits<double>::lowest)();

    const double refPixelW = metaList[0].geotransform[1];
    const double refPixelH = metaList[0].geotransform[5];
    if (std::abs(refPixelW) < 1e-15 || std::abs(refPixelH) < 1e-15) {
        throw RSOperatorError(ErrorCode::InvalidInputData, "Invalid pixel size on first input");
    }

    // Check for rotated/sheared rasters (gt[2] != 0 or gt[4] != 0)
    for (int i = 0; i < inputCount; ++i) {
        const auto& gt = metaList[static_cast<size_t>(i)].geotransform;
        if (std::abs(gt[2]) > 1e-12 || std::abs(gt[4]) > 1e-12) {
            throw RSOperatorError(
                ErrorCode::InvalidInputData,
                "Rotated or sheared raster is not supported in mosaic: "
                    + metaList[static_cast<size_t>(i)].path + "; orthorectify before mosaicking");
        }
    }

    // Pixel-size consistency and Y-axis orientation (P0/P3): mosaicking rasters
    // with different pixel sizes or opposite Y-directions silently misaligns or
    // mirrors data. Reject mismatched inputs with an actionable error.
    const double kPixelTol = 1e-6; // relative tolerance
    for (int i = 1; i < inputCount; ++i) {
        const auto& gt = metaList[static_cast<size_t>(i)].geotransform;
        const double pw = std::abs(gt[1]);
        const double ph = std::abs(gt[5]);
        const bool sizeMismatch =
            (std::abs(pw - std::abs(refPixelW)) > kPixelTol * std::abs(refPixelW))
            || (std::abs(ph - std::abs(refPixelH)) > kPixelTol * std::abs(refPixelH));
        if (sizeMismatch) {
            throw RSOperatorError(
                ErrorCode::InvalidInputData,
                "Pixel size mismatch between " + metaList[0].path + " ("
                    + std::to_string(std::abs(refPixelW)) + " x "
                    + std::to_string(std::abs(refPixelH)) + ") and " + metaList[static_cast<size_t>(i)].path + " ("
                    + std::to_string(pw) + " x " + std::to_string(ph)
                    + "); resample the inputs to a common resolution before mosaicking");
        }

        const bool xDirMismatch = (gt[1] * refPixelW <= 0.0);
        if (xDirMismatch) {
            throw RSOperatorError(
                ErrorCode::InvalidInputData,
                "Raster X-axis orientation mismatch between " + metaList[0].path + " and "
                    + metaList[static_cast<size_t>(i)].path + "; resample/reproject to a common orientation before mosaicking");
        }

        const bool yDirMismatch = (gt[5] * refPixelH <= 0.0);
        if (yDirMismatch) {
            throw RSOperatorError(
                ErrorCode::InvalidInputData,
                "Raster Y-axis orientation mismatch between " + metaList[0].path + " and "
                    + metaList[static_cast<size_t>(i)].path + "; resample/reproject to a common orientation before mosaicking");
        }
    }

    for (const auto& t : metaList) {
        const auto& gt = t.geotransform;
        const double tlX = gt[0];
        const double tlY = gt[3];
        const double brX = gt[0] + t.width * gt[1];
        const double brY = gt[3] + t.height * gt[5];
        unionMinX = (std::min)(unionMinX, (std::min)(tlX, brX));
        unionMinY = (std::min)(unionMinY, (std::min)(tlY, brY));
        unionMaxX = (std::max)(unionMaxX, (std::max)(tlX, brX));
        unionMaxY = (std::max)(unionMaxY, (std::max)(tlY, brY));
    }

    const int64_t outWidth64 = static_cast<int64_t>(std::round((unionMaxX - unionMinX) / std::abs(refPixelW)));
    const int64_t outHeight64 = static_cast<int64_t>(std::round((unionMaxY - unionMinY) / std::abs(refPixelH)));
    if (outWidth64 <= 0 || outHeight64 <= 0
        || outWidth64 > (std::numeric_limits<int>::max)()
        || outHeight64 > (std::numeric_limits<int>::max)()) {
        throw RSOperatorError(ErrorCode::InvalidInputData, "Computed mosaic dimensions are invalid");
    }

    const int outWidth = static_cast<int>(outWidth64);
    const int outHeight = static_cast<int>(outHeight64);

    // Cap memory / dimensions for accidental huge extents
    std::optional<std::uint64_t> outPixels =
        sicnu::processing::checkedMul(static_cast<std::uint64_t>(outWidth),
                                      static_cast<std::uint64_t>(outHeight));
    if (!outPixels || *outPixels > 200'000'000ULL) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "Mosaic output too large (" + std::to_string(outWidth) + "x" +
                                  std::to_string(outHeight) + ")");
    }

    std::array<double, 6> outGT{};
    outGT[0] = (refPixelW < 0) ? unionMaxX : unionMinX;
    outGT[1] = refPixelW;
    outGT[2] = metaList[0].geotransform[2];
    outGT[3] = (refPixelH < 0) ? unionMaxY : unionMinY;
    outGT[4] = metaList[0].geotransform[4];
    outGT[5] = refPixelH;

    for (int i = 0; i < inputCount; ++i) {
        const auto& gt = metaList[static_cast<size_t>(i)].geotransform;
        const double subX = (refPixelW < 0)
                                ? (unionMaxX - gt[0]) / std::abs(refPixelW)
                                : (gt[0] - unionMinX) / std::abs(refPixelW);
        const double subY = (refPixelH < 0)
                                ? (unionMaxY - gt[3]) / std::abs(refPixelH)
                                : (gt[3] - unionMinY) / std::abs(refPixelH);
        // #700: non-integer pixel offsets are silently rounded to the
        // nearest integer (up to half a pixel of misregistration). Grid
        // placement must be pixel-aligned; surface a warning naming the
        // input when it is not, instead of shifting it invisibly.
        constexpr double kSubPixelEps = 1e-6;
        const double fracX = std::abs(subX - std::round(subX));
        const double fracY = std::abs(subY - std::round(subY));
        if (fracX > kSubPixelEps || fracY > kSubPixelEps) {
            context.logWarning(
                "Mosaic input " + std::to_string(i + 1) + " (" +
                metaList[static_cast<size_t>(i)].path + ") is sub-pixel offset against the mosaic "
                "grid (fractional offsets x=" + std::to_string(fracX) + " px, y=" + std::to_string(fracY) +
                " px); the offset is snapped to the nearest pixel, causing up to half a pixel of "
                "misregistration. Re-project/resample the input onto the reference grid for exact "
                "registration.");
        }
        metaList[static_cast<size_t>(i)].offsetX = static_cast<int64_t>(std::round(subX));
        metaList[static_cast<size_t>(i)].offsetY = static_cast<int64_t>(std::round(subY));
    }

    context.reportProgress(0.08, "Creating mosaic output dataset");
    context.throwIfCancelled();

    GdalDatasetWrapper outDs;
    QString outErr;
    // Staged publication (R10-A/PR-2, #617 contract): the mosaic dataset is
    // created beside the target; only a completed, fsynced mosaic is
    // published over it (never truncate a pre-existing product in place).
    const std::string stagedMosaicPath =
        sicnu::geo::atomic_fs::reservedStagedPathFor(outputPath);
    OutputFileCleaner cleaner;
    cleaner.ds = &outDs;
    cleaner.path = QString::fromStdString(stagedMosaicPath);

    if (!outDs.create(cleaner.path, outWidth, outHeight, bandCount,
                      static_cast<int>(GDT_Float32), outGT, metaList[0].projection, &outErr)) {
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              "Failed to create mosaic output: " + outErr.toStdString());
    }

    std::vector<float> outBandNodata(static_cast<size_t>(bandCount), std::numeric_limits<float>::quiet_NaN());
    for (int b = 1; b <= bandCount; ++b) {
        // EN-11-F04: the output is Float32, so NaN never collides with a
        // finite sample. Reusing the first input's sentinel (often 0) makes
        // a later input's real 0 indistinguishable from NoData. Keep a
        // finite sentinel only when every input declares that same value.
        bool unanimous = true;
        bool any = false;
        float shared = std::numeric_limits<float>::quiet_NaN();
        for (const auto& meta : metaList) {
            const float nd = meta.bandNodata[static_cast<size_t>(b - 1)];
            if (std::isnan(nd)) {
                unanimous = false;
                break;
            }
            if (!any) {
                shared = nd;
                any = true;
            } else if (nd != shared) {
                unanimous = false;
                break;
            }
        }
        if (unanimous && any)
            outBandNodata[static_cast<size_t>(b - 1)] = shared;
        outDs.setBandNoDataValue(b, outBandNodata[static_cast<size_t>(b - 1)]);
    }

    // Window streaming mosaic execution:
    // Process the output grid in kTileSize x kTileSize windows across all bands.
    // For each window, read intersecting sub-windows from inputs in index order
    // (later inputs overwrite earlier ones for non-nodata pixels), then write
    // the window directly to the output GeoTIFF.
    struct TileIntersection {
        size_t inputIndex;
        int srcX = 0;
        int srcY = 0;
        int iw = 0;
        int ih = 0;
        int dstRelX = 0;
        int dstRelY = 0;
    };

    std::vector<float> tileOut(static_cast<size_t>(kTileSize) * kTileSize);
    std::vector<float> tileIn(static_cast<size_t>(kTileSize) * kTileSize);

    const int nx = (outWidth + kTileSize - 1) / kTileSize;
    const int ny = (outHeight + kTileSize - 1) / kTileSize;
    const uint64_t totalTiles = static_cast<uint64_t>(nx) * ny;
    uint64_t processedTiles = 0;

    for (int y = 0; y < outHeight; y += kTileSize) {
        const int h = (std::min)(kTileSize, outHeight - y);
        for (int x = 0; x < outWidth; x += kTileSize) {
            const int w = (std::min)(kTileSize, outWidth - x);
            const size_t currentTilePixels = static_cast<size_t>(w) * h;

            // Compute intersections once per spatial tile
            std::vector<TileIntersection> intersections;
            for (int i = 0; i < inputCount; ++i) {
                const auto& meta = metaList[static_cast<size_t>(i)];

                const int64_t interMinX = (std::max)(static_cast<int64_t>(x), meta.offsetX);
                const int64_t interMaxX = (std::min)(static_cast<int64_t>(x + w), meta.offsetX + meta.width);
                const int64_t interMinY = (std::max)(static_cast<int64_t>(y), meta.offsetY);
                const int64_t interMaxY = (std::min)(static_cast<int64_t>(y + h), meta.offsetY + meta.height);

                if (interMinX >= interMaxX || interMinY >= interMaxY) {
                    continue;
                }

                intersections.push_back({
                    static_cast<size_t>(i),
                    static_cast<int>(interMinX - meta.offsetX),
                    static_cast<int>(interMinY - meta.offsetY),
                    static_cast<int>(interMaxX - interMinX),
                    static_cast<int>(interMaxY - interMinY),
                    static_cast<int>(interMinX - x),
                    static_cast<int>(interMinY - y)
                });
            }

            for (int b = 1; b <= bandCount; ++b) {
                const float currentOutNodata = outBandNodata[static_cast<size_t>(b - 1)];
                std::fill(tileOut.begin(), tileOut.begin() + currentTilePixels, currentOutNodata);

                for (const auto& isec : intersections) {
                    if (!inputDatasets[isec.inputIndex].readBandWindow(
                            b, isec.srcX, isec.srcY, isec.iw, isec.ih, tileIn.data())) {
                        throw RSOperatorError(
                            ErrorCode::GdalError,
                            "Failed to read band " + std::to_string(b) + " window from "
                                + metaList[isec.inputIndex].path + " at ("
                                + std::to_string(isec.srcX) + ", " + std::to_string(isec.srcY) + ")");
                    }

                    const float nodata = metaList[isec.inputIndex].bandNodata[static_cast<size_t>(b - 1)];
                    for (int r = 0; r < isec.ih; ++r) {
                        const size_t outRowOffset = static_cast<size_t>(isec.dstRelY + r) * w + isec.dstRelX;
                        const size_t inRowOffset = static_cast<size_t>(r) * isec.iw;
                        for (int c = 0; c < isec.iw; ++c) {
                            const float val = tileIn[inRowOffset + c];
                            const bool valid = std::isfinite(val) && (std::isnan(nodata) || val != nodata);
                            if (valid) {
                                tileOut[outRowOffset + c] = val;
                            }
                        }
                    }
                }

                if (!outDs.writeBandWindow(b, x, y, w, h, tileOut.data())) {
                    throw RSOperatorError(ErrorCode::GdalError,
                                          "Failed to write mosaic window for band " + std::to_string(b)
                                              + " at (" + std::to_string(x) + ", " + std::to_string(y) + ")");
                }
            }

            processedTiles++;
            context.throwIfCancelled();
            context.reportProgress(0.08 + 0.90 * (static_cast<double>(processedTiles) / totalTiles),
                                   "Mosaicking tiles (" + std::to_string(processedTiles) + "/"
                                       + std::to_string(totalTiles) + ")");
        }
    }

    QString closeErr;
    if (!outDs.closeWithError(&closeErr)) {
        throw RSOperatorError(ErrorCode::GdalError,
                              closeErr.isEmpty() ? "Failed to finalize mosaic output" : closeErr.toStdString());
    }
    sicnu::geo::atomic_fs::fsyncFile(stagedMosaicPath);
    sicnu::geo::atomic_fs::publishStagedFile(stagedMosaicPath, outputPath);
    cleaner.committed = true;
    context.reportProgress(1.0, "Mosaic complete");

    Json::Value result(Json::objectValue);
    result["output"] = outputPath;
    result["width"] = outWidth;
    result["height"] = outHeight;
    result["inputCount"] = inputCount;
    return result;
}

} // namespace sicnu::operators::rs
