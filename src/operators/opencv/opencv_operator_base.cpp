/***************************************************************************
 * opencv_operator_base.cpp  —  Common OpenCV operator logic
 ***************************************************************************/
#include "opencv_operator_base.h"
#include "opencv_utils.h"

#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_schema.h"
#include "data/raster/gdal_multiband_block_stream.h"

#include "geospatial/util/atomic_fs.h"

#include <QString>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace sicnu::operators::opencv {

namespace {

/// Streaming tile dimension for the filter path (GdalBlockStream default).
constexpr int kStreamTileDim = 256;

/// Documented ceiling for a streaming filter's halo (kernel radius). Kernels
/// are capped at 101 (#1044), so a radius of 128 is already above every legal
/// filter; the guard keeps a programmatic/foreign caller from sizing a
/// multi-GB per-tile buffer or overflowing `tile + 2*halo` (#1044).
constexpr int kMaxStreamHalo = 128;

/**
 * Converts a raw tile buffer to the operator's NaN convention, mirroring
 * readRasterBandsToMats: with a declared finite NoData, sentinel and
 * non-finite pixels become NaN; without one, values pass through unchanged
 * so valid 0 pixels are never masked (#444).
 */
void maskBufferToNan(float* pixels, size_t count, bool hasNodata, float nodataF) {
    if (!hasNodata) {
        return;
    }
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (size_t i = 0; i < count; ++i) {
        if (!std::isfinite(pixels[i]) || pixels[i] == nodataF) {
            pixels[i] = nan;
        }
    }
}

} // namespace

int OpenCvOperatorBase::neighborhoodRadius(const Json::Value& params) const {
    (void)params;
    return -1; // full-frame by default; windowed filters override
}

Json::Value OpenCvOperatorBase::run(const Json::Value& params, RSOperatorContext& context) {
    validateCommonParams(params);

    const std::string inputPath = requireString(params, "input");
    const std::string outputPath = requireString(params, "output");

    if (!fileExists(inputPath)) {
        throw RSOperatorError(ErrorCode::FileNotFound,
                              "Input raster not found: " + inputPath);
    }

    const int halo = neighborhoodRadius(params);
    if (halo >= 0) {
        return runStreaming(inputPath, outputPath, halo, params, context);
    }

    context.logInfo("Reading raster: " + inputPath);
    // Never write or delete the caller's final path before the complete raster
    // exists. GDAL creators need a non-pre-created staged name; publish is the
    // atomic rename after fsync, so a pre-existing product survives failures.
    // Per-band filters (gaussian, mean, median k<=5, canny) load, filter, and
    // write one band before the next is read, so peak memory is one band.
    const std::string stagedPath = sicnu::geo::atomic_fs::reservedStagedPathFor(outputPath);
    context.logInfo("Writing output: " + outputPath + " (staged)");
    int bandCount = 0;
    std::string writeError;
    bool sourceReadFailed = false;
    try {
        if (!filterBandsToRaster(stagedPath, inputPath,
                                 [&](int index, int count, cv::Mat& band) {
                                     context.throwIfCancelled();
                                     context.reportProgress(
                                         static_cast<double>(index) / count,
                                         "Processing band " + std::to_string(index + 1) + "/" +
                                             std::to_string(count));
                                     applyFilter(band, params);
                                     context.reportProgress(
                                         static_cast<double>(index + 1) / count,
                                         "Finished band " + std::to_string(index + 1));
                                 },
                                 &bandCount, &writeError, &sourceReadFailed)) {
            sicnu::geo::atomic_fs::discardStaged(stagedPath);
            if (sourceReadFailed) {
                throw RSOperatorError(ErrorCode::InvalidInputData,
                                      "Failed to read raster bands from: " + inputPath);
            }
            throw RSOperatorError(ErrorCode::FileNotWritable,
                                  "Failed to write output raster: " + writeError);
        }
    } catch (...) {
        sicnu::geo::atomic_fs::discardStaged(stagedPath);
        throw;
    }
    try {
        sicnu::geo::atomic_fs::fsyncFile(stagedPath);
        sicnu::geo::atomic_fs::publishStagedFile(stagedPath, outputPath);
    } catch (const sicnu::geo::GeoError &error) {
        sicnu::geo::atomic_fs::discardStaged(stagedPath);
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              std::string("Failed to publish output raster: ") + error.what());
    }

    context.reportProgress(1.0, "Complete");

    Json::Value result(Json::objectValue);
    result["output"] = outputPath;
    result["bands"] = bandCount;
    return result;
}

Json::Value OpenCvOperatorBase::runStreaming(const std::string& inputPath,
                                             const std::string& outputPath,
                                             int halo,
                                             const Json::Value& params,
                                             RSOperatorContext& context) {
    GdalDatasetWrapper ds;
    if (!ds.open(QString::fromStdString(inputPath))) {
        throw RSOperatorError(ErrorCode::GdalError, ds.lastError().toStdString());
    }

    const int width = ds.width();
    const int height = ds.height();
    const int bandCount = ds.bandCount();
    if (width <= 0 || height <= 0 || bandCount <= 0) {
        throw RSOperatorError(ErrorCode::InvalidInputData,
                              "Failed to read raster bands from: " + inputPath);
    }
    if (halo > kMaxStreamHalo) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "filter radius " + std::to_string(halo) +
                                  " exceeds the streaming bound " +
                                  std::to_string(kMaxStreamHalo));
    }

    context.logInfo("Streaming raster tiles: " + inputPath);

    // Same staged-publication contract as the full-frame path: partial tiles
    // and abandon() cleanup only ever touch the staging name, never a product
    // already present at outputPath.
    const std::string stagedPath = sicnu::geo::atomic_fs::reservedStagedPathFor(outputPath);
    GdalStreamingOutput out(QString::fromStdString(stagedPath), width, height,
                            bandCount, GDT_Float32, ds.geoTransform(), ds.projection());
    if (!out.isOpen()) {
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              "Failed to create output raster: " + outputPath);
    }

    const float quietNan = std::numeric_limits<float>::quiet_NaN();

    for (int band = 1; band <= bandCount; ++band) {
        context.throwIfCancelled();
        context.reportProgress(static_cast<double>(band - 1) / bandCount,
                               "Processing band " + std::to_string(band) + "/" +
                                   std::to_string(bandCount));

        // Masked read (#444): a declared finite NoData turns sentinel and
        // non-finite pixels into NaN; undeclared NoData passes through so
        // valid 0 pixels survive. Per band, like readRasterBandsToMats.
        bool hasNodata = false;
        const double nodata = ds.bandNoDataValue(band, &hasNodata);
        const bool nodataActive = hasNodata && std::isfinite(nodata);
        const float nodataF = nodataActive ? static_cast<float>(nodata) : 0.0f;

        // Output NoData exactly like writeMatsToRaster (#445): declared
        // sentinels are echoed, undeclared sources declare NaN.
        if (!out.setBandNoDataValue(band, nodataActive ? nodata
                                                       : static_cast<double>(quietNan))) {
            out.abandon();
            throw RSOperatorError(ErrorCode::FileNotWritable,
                                  "Failed to declare NoData on output raster: " + outputPath);
        }

        GdalBlockStream stream(ds, band, kStreamTileDim, kStreamTileDim, halo);
        std::vector<float> buf(static_cast<size_t>(kStreamTileDim + 2 * halo) *
                               static_cast<size_t>(kStreamTileDim + 2 * halo));

        bool complete = false;
        try {
            complete = stream.forEach([&](const GdalBlockStream::Tile& tile,
                                          const float* pixels) {
                context.throwIfCancelled();

                const int bufW = tile.bufferWidth;
                const int bufH = tile.bufferHeight;
                const size_t bufPixels = static_cast<size_t>(bufW) * bufH;
                std::copy(pixels, pixels + bufPixels, buf.begin());
                maskBufferToNan(buf.data(), bufPixels, nodataActive, nodataF);

                // Filter the real-data window inside the halo buffer: the
                // kernel then extrapolates its own border exactly where the
                // full-frame call would at the raster border, and interior
                // tiles are covered by real halo — verified bit-exact for the
                // replicate/echo kernels (median/sobel/laplacian). The
                // masked-normalized kernels (gaussian/mean) cannot be tiled
                // bit-exactly and stay on the full-frame path (see their
                // neighborhoodRadius overrides).
                const int readX = std::max(0, tile.xOffset - halo);
                const int readY = std::max(0, tile.yOffset - halo);
                const int readW = std::min(width, tile.xOffset + tile.width + halo) - readX;
                const int readH = std::min(height, tile.yOffset + tile.height + halo) - readY;
                const int dstX = (tile.xOffset - halo < 0) ? (halo - tile.xOffset) : 0;
                const int dstY = (tile.yOffset - halo < 0) ? (halo - tile.yOffset) : 0;

                cv::Mat bufMat(bufH, bufW, CV_32FC1, buf.data());
                cv::Mat roi = bufMat(cv::Rect(dstX, dstY, readW, readH));
                applyFilter(roi, params);

                // Core pixels always sit at (halo, halo) in the buffer.
                cv::Mat core = bufMat(cv::Rect(halo, halo, tile.width, tile.height)).clone();
                if (nodataActive) {
                    float* corePtr = core.ptr<float>();
                    const size_t corePixels = static_cast<size_t>(tile.width) * tile.height;
                    for (size_t i = 0; i < corePixels; ++i) {
                        if (std::isnan(corePtr[i])) {
                            corePtr[i] = nodataF;
                        }
                    }
                }

                if (!out.writeTile(band, tile, core.ptr<float>())) {
                    out.abandon();
                    throw RSOperatorError(ErrorCode::GdalError,
                                          "Failed to write tile of output band " +
                                              std::to_string(band) + ": " + outputPath);
                }
                return true;
            });
        } catch (...) {
            out.abandon(); // destructor closes and removes the partial output
            throw;
        }
        if (!complete) {
            out.abandon();
            throw RSOperatorError(ErrorCode::GdalError,
                                  "Failed to read raster band " + std::to_string(band) +
                                      " from: " + inputPath);
        }

        context.reportProgress(static_cast<double>(band) / bandCount,
                               "Finished band " + std::to_string(band));
    }

    context.logInfo("Writing output: " + outputPath + " (staged)");
    QString writeError;
    if (!out.closeWithError(&writeError)) {
        sicnu::geo::atomic_fs::discardStaged(stagedPath);
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              "Failed to write output raster: " + writeError.toStdString());
    }
    try {
        sicnu::geo::atomic_fs::fsyncFile(stagedPath);
        sicnu::geo::atomic_fs::publishStagedFile(stagedPath, outputPath);
    } catch (const sicnu::geo::GeoError &error) {
        sicnu::geo::atomic_fs::discardStaged(stagedPath);
        throw RSOperatorError(ErrorCode::FileNotWritable,
                              std::string("Failed to publish output raster: ") + error.what());
    }

    context.reportProgress(1.0, "Complete");

    Json::Value result(Json::objectValue);
    result["output"] = outputPath;
    result["bands"] = bandCount;
    return result;
}

void OpenCvOperatorBase::validateCommonParams(const Json::Value& params) const {
    if (!params.isObject()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "Operator parameters must be a JSON object");
    }
    // Touch required string fields so errors match requireString wording.
    requireString(params, "input");
    requireString(params, "output");
}

Json::Value OpenCvOperatorBase::operatorSchemaProperties() const {
    return Json::Value(Json::objectValue);
}

std::vector<std::string> OpenCvOperatorBase::operatorRequiredParams() const {
    return {};
}

Json::Value OpenCvOperatorBase::buildSchema(const std::string& title,
                                            const std::string& description) const {
    using namespace schema;
    Json::Value props(Json::objectValue);
    props["input"] = makeRasterParam("input", "Input raster file path");
    props["output"] = makeOutputParam("output", "Output raster file path", "tif");
    props["band"] = makeIntegerParam("band", "Band to process (1-based; ignored, all bands are processed)", 1);

    Json::Value opProps = operatorSchemaProperties();
    for (const auto& member : opProps.getMemberNames()) {
        props[member] = opProps[member];
    }

    Json::Value outputs(Json::objectValue);
    outputs["output"] = makeRasterParam("output", "Output raster file path");
    outputs["bands"] = makeIntegerParam("bands", "Number of output bands");

    Json::Value root = makeRootSchema(title, description, props, outputs);

    std::vector<std::string> required = {"input", "output"};
    std::vector<std::string> opRequired = operatorRequiredParams();
    required.insert(required.end(), opRequired.begin(), opRequired.end());
    root["required"] = makeRequired(required);

    return root;
}

} // namespace sicnu::operators::opencv
