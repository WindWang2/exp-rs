/***************************************************************************
 * rs_register_images_operator.cpp — F13
 ***************************************************************************/
#include "rs_register_images_operator.h"

#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "operators/algorithms/geometric_transform.h"
#include "operators/algorithms/registration/multimodal_matcher.h"
#include "operators/algorithms/registration/registration_quality.h"
#include "operators/algorithms/resampler.h"
#include "geospatial/util/atomic_fs.h"

#include <gdal_priv.h>

#include <QFile>
#include <QString>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace sicnu::operators::rs {

using namespace params;

namespace {

const std::vector<std::string> s_metric = {
    "auto", "phase_correlation", "mutual_information", "ncc"};
const std::vector<std::string> s_resampling = {"nearest", "bilinear", "cubic", "lanczos"};

struct DatasetCloser {
    void operator()(GDALDataset* dataset) const
    {
        if (dataset)
            GDALClose(dataset);
    }
};

std::unique_ptr<GDALDataset, DatasetCloser> openReadOnly(const std::string& path)
{
    GDALAllRegister();
    return std::unique_ptr<GDALDataset, DatasetCloser>(
        static_cast<GDALDataset*>(GDALOpen(path.c_str(), GA_ReadOnly)));
}

/// Bounded band-1 reader with the dataset's geotransform. Reports the RAW
/// raster dims alongside the decimated buffer dims so callers can rescale
/// geotransforms for the buffer grid.
bool readBand1Bounded(GDALDataset* dataset, int maxDim, int& width, int& height,
                      std::vector<float>& buffer, double geoTransform[6], int& rawW, int& rawH)
{
    rawW = dataset->GetRasterXSize();
    rawH = dataset->GetRasterYSize();
    const int longest = std::max(rawW, rawH);
    // rawW * maxDim is an int multiply. A wide scene (rawW > INT_MAX/maxDim,
    // easy once maxDim is 4096) overflows before the division and the
    // decimated grid is nonsense. The quotient itself fits in int: it is
    // at most maxDim.
    if (longest > maxDim && longest > 0) {
        width = static_cast<int>(std::max(
            1LL, static_cast<long long>(rawW) * maxDim / longest));
        height = static_cast<int>(std::max(
            1LL, static_cast<long long>(rawH) * maxDim / longest));
    } else {
        width = rawW;
        height = rawH;
    }
    dataset->GetGeoTransform(geoTransform);
    buffer.assign(static_cast<std::size_t>(width) * height, 0.0f);
    // #1906: a vector dataset opens, but GetRasterBand(1) is null.
    if (dataset->GetRasterCount() < 1)
        return false;
    GDALRasterBand* band = dataset->GetRasterBand(1);
    if (!band)
        return false;
    if (band->RasterIO(GF_Read, 0, 0, rawW, rawH, buffer.data(), width, height, GDT_Float32,
                       0, 0)
        != CE_None)
        return false;
    int hasNodata = 0;
    const double nodata = band->GetNoDataValue(&hasNodata);
    const bool finiteNodata = hasNodata && std::isfinite(nodata);
    const float nodataF = static_cast<float>(nodata);
    for (float& value : buffer) {
        if (!std::isfinite(value) || (finiteNodata && value == nodataF))
            value = std::numeric_limits<float>::quiet_NaN();
    }
    return true;
}

::rs::algorithms::ResampleMethod parseResampling(const std::string& name)
{
    if (name == "nearest")
        return ::rs::algorithms::ResampleMethod::NearestNeighbor;
    if (name == "cubic")
        return ::rs::algorithms::ResampleMethod::CubicConvolution;
    if (name == "lanczos")
        return ::rs::algorithms::ResampleMethod::Lanczos;
    return ::rs::algorithms::ResampleMethod::Bilinear;
}

} // namespace

Json::Value RsRegisterImagesOperator::schema() const
{
    using namespace schema;
    Json::Value props(Json::objectValue);
    props["source"] = makeStringParam("source", "Moving raster (band 1) to register", "");
    props["reference"] = makeStringParam("reference", "Reference raster (defines output grid)", "");
    props["output"] = makeOutputParam("output", "Registered output GeoTIFF (Float32)", "tif");
    props["reportPath"] = makeStringParam(
        "reportPath", "Optional JSON quality report sidecar "
                      "(exp_rs_registration_quality/1)",
        "");
    props["metric"] = makeEnumParam("metric", "Cross-modal similarity metric", s_metric, "auto");
    props["maxDim"] = makeIntegerParam(
        "maxDim", "Long-side processing cap in px (bounded memory)", 1024);
    props["resampling"] = makeEnumParam("resampling", "Warp resampling kernel", s_resampling,
                                        "bilinear");

    Json::Value outputs(Json::objectValue);
    outputs["output"] = makeOutputParam("output", "Registered output GeoTIFF", "tif");
    outputs["status"] = makeStringParam("status", "success | low_confidence", "");
    outputs["reason"] = makeStringParam("reason", "Refusal/low-confidence reason code", "");
    outputs["inlierCount"] = makeIntegerParam("inlierCount", "Consensus inlier count", 0);
    outputs["inlierRmsePx"] = makeNumberParam("inlierRmsePx", "Consensus RMSE (px)", 0.0);
    outputs["coverageRatio"] = makeNumberParam("coverageRatio", "Full-extent coverage ratio", 0.0);
    outputs["rmsePx"] = makeNumberParam("rmsePx", "Quality RMSE (px)", 0.0);
    outputs["ce90Px"] = makeNumberParam("ce90Px", "Empirical CE90 (px)", 0.0);
    // swarm-review OPS-R1-5: maxDim caps PROCESSING, but the delivered raster
    // lands on the decimated reference grid when the cap bites — declare the
    // delivered grid instead of letting consumers assume reference resolution.
    outputs["outputWidth"] = makeIntegerParam(
        "outputWidth", "Delivered raster width in px (reference width, or the decimated width when maxDim capped it)", 0);
    outputs["outputHeight"] = makeIntegerParam(
        "outputHeight", "Delivered raster height in px (reference height, or the decimated height when maxDim capped it)", 0);
    outputs["outputGridDecimated"] = makeBooleanParam(
        "outputGridDecimated", "True when maxDim capped the reference grid and the output is decimated", false);

    Json::Value root = makeRootSchema(displayName(), description(), props, outputs);
    root["required"] = makeRequired({"source", "reference", "output"});
    return root;
}

Json::Value RsRegisterImagesOperator::metadata() const
{
    Json::Value meta(Json::objectValue);
    meta["group"] = group();
    meta["provider"] = "rs";
    meta["tags"] = Json::Value(Json::arrayValue);
    meta["tags"].append("registration");
    meta["tags"].append("multimodal");
    meta["tags"].append("optical-sar");
    meta["purpose"] = "Cross-modal image registration with honest refusal semantics";
    meta["prerequisites"].append("Source and reference rasters readable by GDAL");
    meta["workflowHints"].append(
        "metric=auto runs phase correlation coarsely and mutual information finely");
    meta["workflowHints"].append(
        "A refused job writes no output; low_confidence outputs need review");
    meta["workflowHints"].append(
        "Pairwise tx/ty from this operator feeds rs:stack_register for multi-scene adjustment");
    return meta;
}

Json::Value RsRegisterImagesOperator::executionEstimate() const
{
    Json::Value est(Json::objectValue);
    est["tileWidth"] = 0;
    est["tileHeight"] = 0;
    // Three Float32 buffers at the maxDim cap + FFT scratch, bounded.
    const double dim = 1024.0;
    est["estimatedRamBytes"] = 3.0 * dim * dim * 4.0 + 4.0 * 1024 * 1024;
    est["temporaryDiskBytes"] = 0;
    return est;
}

Json::Value RsRegisterImagesOperator::run(const Json::Value& p, RSOperatorContext& context)
{
    const std::string sourcePath = requireString(p, "source");
    const std::string refPath = requireString(p, "reference");
    const std::string outputPath = requireString(p, "output");
    const std::string reportPath =
        p.isMember("reportPath") && p["reportPath"].isString() ? p["reportPath"].asString()
                                                               : std::string();
    const std::string metric = getEnum(p, "metric", s_metric, "auto");
    int maxDim = getInt(p, "maxDim", 1024);
    maxDim = std::clamp(maxDim, 64, 4096);
    const std::string resampling = getEnum(p, "resampling", s_resampling, "bilinear");

    context.reportProgress(0.05, "Opening rasters");
    context.throwIfCancelled();

    auto src = openReadOnly(sourcePath);
    auto ref = openReadOnly(refPath);
    if (!src || !ref)
        throw RSOperatorError(ErrorCode::ComputationError,
                              "Failed to open source or reference raster with GDAL");
    // #1906: require a real band on both inputs before any RasterIO.
    if (src->GetRasterCount() < 1 || !src->GetRasterBand(1) || ref->GetRasterCount() < 1
        || !ref->GetRasterBand(1))
        throw RSOperatorError(ErrorCode::InvalidInputData,
                              "Source and reference must each expose a raster band");
    // The reference DEFINES the output grid: without georeferencing the
    // output would carry a fabricated unit geotransform and no projection
    // (an un-locatable product). Refuse like rs:rasterize does.
    double refGtCheck[6] = {0, 1, 0, 0, 0, 1};
    if (ref->GetGeoTransform(refGtCheck) != CE_None)
        throw RSOperatorError(ErrorCode::InvalidInputData,
                              "Reference raster carries no geotransform; cannot define the "
                              "registered output grid");
    {
        const char* refProjCheck = ref->GetProjectionRef();
        if (!refProjCheck || *refProjCheck == '\0')
            throw RSOperatorError(ErrorCode::InvalidInputData,
                                  "Reference raster carries no CRS; cannot define the "
                                  "registered output grid");
    }

    int srcW = 0, srcH = 0, refW = 0, refH = 0;
    double refGt[6] = {0, 1, 0, 0, 0, 1};
    std::vector<float> srcData, refData;
    int rawSrcW = 0, rawSrcH = 0, rawRefW = 0, rawRefH = 0;
    double srcGtUnused[6] = {0, 1, 0, 0, 0, 1};
    if (!readBand1Bounded(src.get(), maxDim, srcW, srcH, srcData, srcGtUnused, rawSrcW, rawSrcH)
        || !readBand1Bounded(ref.get(), maxDim, refW, refH, refData, refGt, rawRefW, rawRefH))
        throw RSOperatorError(ErrorCode::ComputationError,
                              "Failed to read band 1 of source or reference raster");
    // The warp must treat the SOURCE's declared sentinel as void, not only the
    // resampler's -9999 default (a -3.4e38/0-void source would otherwise enter
    // resampling as data). NaN declarations already void via the resampler's
    // isnan rule; the -9999 fill/default stays for undeclared sources.
    int srcHasNodata = 0;
    const double srcNodata = src->GetRasterBand(1)->GetNoDataValue(&srcHasNodata);
    const double warpNodata =
        (srcHasNodata && std::isfinite(srcNodata)) ? srcNodata : -9999.0;
    const std::string refProjection = [&] {
        const char* proj = ref->GetProjectionRef();
        return (proj && *proj) ? std::string(proj) : std::string();
    }();
    src.reset();
    ref.reset();

    context.reportProgress(0.25, "Cross-modal matching");
    context.throwIfCancelled();

    sicnu::registration::MultimodalMatchOptions options;
    if (metric == "phase_correlation")
        options.metric = sicnu::registration::MatchMetric::PhaseCorrelation;
    else if (metric == "mutual_information")
        options.metric = sicnu::registration::MatchMetric::MutualInformation;
    else if (metric == "ncc")
        options.metric = sicnu::registration::MatchMetric::NormalizedCrossCorrelation;

    const auto match = sicnu::registration::MultimodalMatcher::matchImages(
        srcData.data(), srcW, srcH, refData.data(), refW, refH, options);

    if (match.status == sicnu::registration::RegistrationStatus::Refused) {
        // Fail closed: a refusal writes nothing.
        throw RSOperatorError(
            ErrorCode::ComputationError,
            "Registration refused (" + match.reason.toStdString() + "); no output written");
    }

    context.reportProgress(0.65, "Fitting transform and warping");
    context.throwIfCancelled();

    // Affine fit over the consensus inliers (backward map for the warp).
    std::vector<std::pair<double, double>> fitSrc, fitDst;
    for (const auto& pt : match.points) {
        if (!pt.inlier)
            continue;
        fitSrc.emplace_back(pt.srcX, pt.srcY);
        fitDst.emplace_back(pt.dstX, pt.dstY);
    }
    if (fitSrc.size() < 3)
        throw RSOperatorError(ErrorCode::ComputationError,
                              "Fewer than three consensus inliers; no output written");
    const auto transform =
        ::rs::algorithms::GeometricTransform::solve(::rs::algorithms::TransformModel::Affine, fitSrc,
                                                  fitDst);
    if (!transform.success)
        throw RSOperatorError(ErrorCode::ComputationError,
                              "Post-consensus affine fit failed; no output written");

    // The fitted affine lives in DECIMATED-BUFFER pixel space (the same space
    // the matcher used). The warp therefore runs with identity geotransforms —
    // buffer pixel in, buffer pixel out — and the output file carries the
    // DECIMATION-AWARE reference geotransform so world coordinates stay exact
    // (P0 review finding: mixing pixel-space fits with world-space gts
    // silently warped products; buffer-pixel space keeps one frame).
    //
    // swarm-review OPS-R1-5: when maxDim capped the reference, the delivered
    // raster is the DECIMATED reference grid — a processing cap that used to
    // silently become the delivery resolution. A full-resolution warp is not
    // available on this path (it would need the full-resolution source
    // resident, defeating the bounded-memory contract the cap exists for), so
    // the output grid is declared explicitly in the result (and warned about
    // here) instead of assumed to be the reference grid.
    const bool refDecimated = ( refW != rawRefW || refH != rawRefH );
    if ( refDecimated )
    {
        context.logWarning(
            "Reference long side " + std::to_string( std::max( rawRefW, rawRefH ) )
            + " px exceeds maxDim " + std::to_string( maxDim )
            + "; the delivered output grid is the decimated reference grid "
            + std::to_string( refW ) + "x" + std::to_string( refH )
            + " (processing cap, not a delivery-resolution choice) — pass a "
              "larger maxDim for full-resolution output" );
    }
    // Decimation rescales BOTH affine axes: gt[2] is the x-contribution of
    // one ROW step (scaled by the row decimation), gt[4] the y-contribution
    // of one COLUMN step. Only scaling gt[1]/gt[5] mis-placed rotated
    // references.
    const double sx = static_cast<double>(rawRefW) / refW;
    const double sy = static_cast<double>(rawRefH) / refH;
    double refGtBuf[6] = {refGt[0], refGt[1] * sx, refGt[2] * sy,
                          refGt[3], refGt[4] * sx, refGt[5] * sy};
    const double identityGt[6] = {0.0, 1.0, 0.0, 0.0, 0.0, 1.0};

    std::vector<float> outData(static_cast<std::size_t>(refW) * refH, 0.0f);
    ::rs::algorithms::WarpOptions warp;
    warp.method = parseResampling(resampling);
    // The product keeps the source radiometry: no [0,1] clamping (the
    // WarpOptions default range is for normalized rasters only).
    warp.clampRange = false;
    warp.noDataValue = warpNodata;
    if (!::rs::algorithms::Resampler::warpRaster(srcData.data(), srcW, srcH, identityGt,
                                                 outData.data(), refW, refH, identityGt,
                                                 [&transform](double x, double y) {
                                                     return ::rs::algorithms::GeometricTransform::
                                                         applyBackward(transform, x, y);
                                                 },
                                                 warp))
        throw RSOperatorError(ErrorCode::ComputationError, "Warp failed; no output written");

    // sampleNearest copies the source sample unchanged. readBand1Bounded
    // rewrote declared NoData to NaN, so nearest would publish NaN while
    // SetNoDataValue still declares the finite warpNodata sentinel.
    // Weighted kernels already return that sentinel; make nearest match it.
    if (warp.method == ::rs::algorithms::ResampleMethod::NearestNeighbor) {
        const float sentinel = static_cast<float>(warp.noDataValue);
        for (float& value : outData) {
            if (!std::isfinite(value))
                value = sentinel;
        }
    }

    // EN-11-F08: stage the GeoTIFF. Create() on the final path truncates a
    // previous product, and a flush error used to be ignored after that.
    GDALDriver* driver = GetGDALDriverManager()->GetDriverByName("GTiff");
    if (!driver)
        throw RSOperatorError(ErrorCode::ComputationError, "GTiff driver unavailable");
    const QString stagedOut = QString::fromStdString(
        sicnu::geo::atomic_fs::reservedStagedPathFor(outputPath));
    GDALDataset* outDs = driver->Create(stagedOut.toUtf8().constData(), refW, refH, 1, GDT_Float32,
                                        nullptr);
    if (!outDs)
        throw RSOperatorError(ErrorCode::ComputationError,
                              "Cannot create output raster: " + outputPath);
    // The shared warp seam fills unmapped target pixels with warp.noDataValue
    // (the source's declared sentinel, -9999 when undeclared); declare the
    // same value so the voids are readable NoData instead of undeclared magic
    // values (R4 NoData audit; source-sentinel contract closed in R5).
    outDs->GetRasterBand(1)->SetNoDataValue(warp.noDataValue);
    outDs->SetGeoTransform(refGtBuf);
    if (!refProjection.empty())
        outDs->SetProjection(refProjection.c_str());
    if (outDs->GetRasterBand(1)->RasterIO(GF_Write, 0, 0, refW, refH, outData.data(), refW, refH,
                                          GDT_Float32, 0, 0)
        != CE_None) {
        GDALClose(outDs);
        sicnu::geo::atomic_fs::discardStaged(stagedOut.toStdString());
        throw RSOperatorError(ErrorCode::ComputationError, "Failed to write output raster");
    }
    if (GDALClose(outDs) != CE_None) {
        sicnu::geo::atomic_fs::discardStaged(stagedOut.toStdString());
        throw RSOperatorError(ErrorCode::ComputationError,
                              "Failed to flush output raster; previous output kept");
    }
    try {
        sicnu::geo::atomic_fs::publishStagedFile(stagedOut.toStdString(), outputPath);
    } catch (const sicnu::geo::GeoError& e) {
        sicnu::geo::atomic_fs::discardStaged(stagedOut.toStdString());
        throw RSOperatorError(ErrorCode::ComputationError,
                              std::string("Failed to publish output raster: ") + e.what());
    }

    context.reportProgress(0.9, "Quality report");
    // Points live in the decimated SOURCE pixel grid; the quality products
    // must anchor to that extent (P2 review finding).
    const auto quality = sicnu::registration::RegistrationQuality::evaluate(
        match.points, srcW, srcH, match.coverageRatio);
    const auto field =
        sicnu::registration::RegistrationQuality::residualField(match.points, srcW, srcH, 8);

    if (!reportPath.empty()) {
        const QJsonObject doc = sicnu::registration::RegistrationQuality::toJson(
            quality, field, sicnu::registration::statusToString(match.status), match.reason);
        if (!sicnu::registration::RegistrationQuality::writeReportAtomic(
                QString::fromStdString(reportPath), doc))
            throw RSOperatorError(ErrorCode::ComputationError,
                                  "Failed to write the quality report sidecar (output raster "
                                  "was already written)");
    }

    context.reportProgress(1.0, "Registration complete");
    Json::Value result(Json::objectValue);
    result["output"] = outputPath;
    result["status"] = sicnu::registration::statusToString(match.status).toStdString();
    result["reason"] = match.reason.toStdString();
    result["inlierCount"] = match.inlierCount;
    result["inlierRmsePx"] = match.inlierRmse;
    result["coverageRatio"] = match.coverageRatio;
    result["rmsePx"] = quality.rmse;
    result["ce90Px"] = quality.ce90;
    result["matchGrid"] = std::to_string(srcW) + "x" + std::to_string(srcH) + " -> "
                          + std::to_string(refW) + "x" + std::to_string(refH);
    // swarm-review OPS-R1-5: explicit delivered-grid declaration (see the
    // decimation note above): consumers must not assume reference resolution.
    result["outputWidth"] = refW;
    result["outputHeight"] = refH;
    result["referenceWidth"] = rawRefW;
    result["referenceHeight"] = rawRefH;
    result["maxDim"] = maxDim;
    result["outputGridDecimated"] = refDecimated;
    return result;
}

} // namespace sicnu::operators::rs
