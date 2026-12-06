/***************************************************************************
 * opencv_filter_operators.cpp  —  OpenCV filter operator implementations
 ***************************************************************************/
#include "opencv_filter_operators.h"
#include "opencv_utils.h"

#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

namespace sicnu::operators::opencv {

using namespace schema;
namespace {

// Windowed filters stream per tile with a kernel-radius halo; a 1-pixel
// minimum keeps kSize==1 kernels (identity Gaussian/median, thin Sobel)
// inside the haloed stream path where the math is identical.
// #1044: the radius sizes the streaming halo buffer, so the kernel is
// validated (odd, ≤ kMaxKernelPx) HERE — before runStreaming allocates —
// not only inside applyFilter after the buffer exists.
int oddKernelRadius(const Json::Value& params, const char* key, int defaultSize) {
    const int size = getInt(params, key, defaultSize);
    if (!isValidKernelSize(size)) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              std::string(key) +
                              " must be a positive odd integer <= 101");
    }
    return std::max(1, size / 2);
}

// Exact windowed selection median for float32 kernels > 5 (#2088): OpenCV
// medianBlur supports CV_32F only at ksize 3|5; this path preserves the
// ORIGINAL float values (no UInt8 rescale), excludes NaN taps (all-NaN
// window → NaN), replicates borders exactly like cv::medianBlur, and uses
// one bounded k×k tap buffer.
void medianLargeKernel32F(cv::Mat& img, int k) {
    const int r = k / 2;
    const int w = img.cols;
    const int h = img.rows;
    if (w <= 0 || h <= 0)
        return;
    const cv::Mat src = img.clone(); // in-place safety
    std::vector<float> taps;
    taps.reserve(static_cast<size_t>(k) * k);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            taps.clear();
            for (int j = -r; j <= r; ++j) {
                const int sy = std::clamp(y + j, 0, h - 1); // BORDER_REPLICATE
                for (int i = -r; i <= r; ++i) {
                    const int sx = std::clamp(x + i, 0, w - 1);
                    const float v = src.at<float>(sy, sx);
                    if (std::isfinite(v))
                        taps.push_back(v);
                }
            }
            if (taps.empty()) {
                img.at<float>(y, x) = nan;
                continue;
            }
            const size_t mid = taps.size() / 2;
            std::nth_element(taps.begin(), taps.begin() + static_cast<long>(mid),
                             taps.end());
            float median = taps[mid];
            if ((taps.size() & 1u) == 0u) {
                // Even valid count: mean of the two central order statistics
                // (0-based mid-1 and mid) — the lower partner is the max of
                // the lower half nth_element already partitioned. Summed in
                // double so FLT_MAX-scale values cannot overflow.
                const float lower =
                    *std::max_element(taps.begin(), taps.begin() + static_cast<long>(mid));
                median = static_cast<float>( 0.5 * ( static_cast<double>( lower )
                                                     + static_cast<double>( median ) ) );
            }
            img.at<float>(y, x) = median;
        }
    }
}

// countNonZero returns int. A non-positive side is not a full mask, and an
// area above INT_MAX cannot prove one: callers take the NaN-aware path.
// fitsInInt keeps today's == / < comparisons on the exact product.
struct MaskPixelArea {
    bool positive = false;
    bool fitsInInt = false;
    int area = 0;
};

MaskPixelArea maskPixelArea(const cv::Mat& mask) {
    MaskPixelArea result;
    if (mask.rows <= 0 || mask.cols <= 0)
        return result;
    result.positive = true;
    const std::int64_t product =
        static_cast<std::int64_t>(mask.rows) * static_cast<std::int64_t>(mask.cols);
    if (product > static_cast<std::int64_t>(std::numeric_limits<int>::max()))
        return result;
    result.fitsInInt = true;
    result.area = static_cast<int>(product);
    return result;
}

void applyNormalizedFilter(cv::Mat& srcDst, const std::function<void(const cv::Mat&, cv::Mat&)>& filterFn) {
    cv::Mat mask;
    cv::compare(srcDst, srcDst, mask, cv::CMP_EQ); // 255 for non-NaN, 0 for NaN
    const int nonZero = cv::countNonZero(mask);
    const MaskPixelArea pixels = maskPixelArea(mask);
    if (pixels.fitsInInt && nonZero == pixels.area) {
        cv::Mat out;
        filterFn(srcDst, out);
        out.copyTo(srcDst);
        return;
    }
    // An area above INT_MAX can wrap countNonZero to 0; that is not "all NaN".
    if (nonZero == 0 && (!pixels.positive || pixels.fitsInInt)) {
        srcDst.setTo(std::numeric_limits<float>::quiet_NaN());
        return;
    }

    cv::Mat cleanSrc = srcDst.clone();
    cleanSrc.setTo(0.0f, ~mask);
    cv::Mat maskF, filteredData, filteredMask;
    mask.convertTo(maskF, CV_32F, 1.0 / 255.0);
    filterFn(cleanSrc, filteredData);
    filterFn(maskF, filteredMask);
    cv::Mat validMask = (filteredMask > 1e-4f);
    cv::divide(filteredData, filteredMask, filteredData);
    filteredData.setTo(std::numeric_limits<float>::quiet_NaN(), ~validMask);
    filteredData.copyTo(srcDst);
}

} // namespace

// ---------- Gaussian Blur ----------

Json::Value OpenCvGaussianBlurOperator::schema() const {
    return buildSchema(displayName(), description());
}

Json::Value OpenCvGaussianBlurOperator::metadata() const {
    Json::Value meta = RSOperator::metadata();
    meta["tags"].append("opencv");
    meta["tags"].append("filter");
    meta["tags"].append("blur");
    meta["purpose"] = "Smooth image using a Gaussian kernel";
    meta["useCases"].append("Noise reduction before edge detection");
    meta["limitations"].append("Kernel size must be a positive odd integer");
    return meta;
}

Json::Value OpenCvGaussianBlurOperator::operatorSchemaProperties() const {
    Json::Value props(Json::objectValue);
    props["kernelSize"] = makeIntegerParam("kernelSize", "Gaussian kernel size (odd)", 5);
    props["sigma"] = makeNumberParam("sigma", "Gaussian sigma", 1.0);
    return props;
}

int OpenCvGaussianBlurOperator::neighborhoodRadius(const Json::Value& params) const {
    (void)params;
    // NOT streamable bit-exactly: applyNormalizedFilter's mask division must
    // see NoData holes and the reflect101 image of the MASK across the whole
    // raster edge — a tile buffer reproduces values but not the mask's
    // reflection. Keep the full-frame path; median/sobel/laplacian stream.
    return -1;
}

void OpenCvGaussianBlurOperator::applyFilter(cv::Mat& srcDst, const Json::Value& params) const {
    const int kernelSize = getInt(params, "kernelSize", 5);
    const double sigma = getDouble(params, "sigma", 1.0);
    if (!isValidKernelSize(kernelSize)) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "kernelSize must be a positive odd integer <= 101");
    }
    applyNormalizedFilter(srcDst, [&](const cv::Mat& in, cv::Mat& out) {
        cv::GaussianBlur(in, out, cv::Size(kernelSize, kernelSize), sigma);
    });
}

// ---------- Mean (box) Blur ----------

Json::Value OpenCvMeanBlurOperator::schema() const {
    return buildSchema(displayName(), description());
}

Json::Value OpenCvMeanBlurOperator::metadata() const {
    Json::Value meta = RSOperator::metadata();
    meta["tags"].append("opencv");
    meta["tags"].append("filter");
    meta["tags"].append("mean");
    meta["tags"].append("box");
    meta["purpose"] = "Smooth image with a uniform (mean) kernel";
    meta["useCases"].append("Simple noise reduction before classification");
    return meta;
}

Json::Value OpenCvMeanBlurOperator::operatorSchemaProperties() const {
    Json::Value props(Json::objectValue);
    props["kernelSize"] = makeIntegerParam("kernelSize", "Box kernel size (odd positive integer)", 3);
    return props;
}

int OpenCvMeanBlurOperator::neighborhoodRadius(const Json::Value& params) const {
    (void)params;
    // See OpenCvGaussianBlurOperator::neighborhoodRadius: masked-normalized
    // convolution does not tile bit-exactly; keep the full-frame path.
    return -1;
}

void OpenCvMeanBlurOperator::applyFilter(cv::Mat& srcDst, const Json::Value& params) const {
    const int kernelSize = getInt(params, "kernelSize", 3);
    if (!isValidKernelSize(kernelSize)) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "kernelSize must be a positive odd integer <= 101");
    }
    applyNormalizedFilter(srcDst, [&](const cv::Mat& in, cv::Mat& out) {
        cv::blur(in, out, cv::Size(kernelSize, kernelSize));
    });
}

// ---------- Median Blur ----------

Json::Value OpenCvMedianBlurOperator::schema() const {
    return buildSchema(displayName(), description());
}

Json::Value OpenCvMedianBlurOperator::metadata() const {
    Json::Value meta = RSOperator::metadata();
    meta["tags"].append("opencv");
    meta["tags"].append("filter");
    meta["tags"].append("median");
    meta["purpose"] = "Remove salt-and-pepper noise using median filtering";
    return meta;
}

Json::Value OpenCvMedianBlurOperator::operatorSchemaProperties() const {
    Json::Value props(Json::objectValue);
    props["kernelSize"] = makeIntegerParam(
        "kernelSize",
        "Median kernel size (odd; 3|5 use OpenCV, larger kernels use an exact "
        "float32 selection median — NaN-aware, replicate borders)",
        3);
    return props;
}

int OpenCvMedianBlurOperator::neighborhoodRadius(const Json::Value& params) const {
    const int kernelSize = getInt(params, "kernelSize", 3);
    if (kernelSize > 5)
    {
        // The exact selection median (#2088) is order-statistic only — no
        // cross-tile state — so it streams tile-by-tile with a k/2 halo,
        // bit-identical to the full-frame result (the halo replicates the
        // raster border exactly where the kernel's clamp would).
        if (!isValidKernelSize(kernelSize)) {
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "kernelSize must be a positive odd integer <= 101");
        }
        return kernelSize / 2;
    }
    // FullRaster on purpose: cv::medianBlur's ordering of NaN inside a window
    // is unspecified and differs between a full image and an ROI view, so the
    // streamed tiles cannot reproduce the full-frame output on NaN ringtones
    // (parity review). Sobel/Laplacian (NaN-echo semantics) stream.
    return -1;
}

void OpenCvMedianBlurOperator::applyFilter(cv::Mat& srcDst, const Json::Value& params) const {
    const int kernelSize = getInt(params, "kernelSize", 3);
    if (!isValidKernelSize(kernelSize)) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "kernelSize must be a positive odd integer <= 101");
    }
    if (kernelSize > 5) {
        // OpenCV's medianBlur supports CV_32F only for ksize 3|5 (verified
        // against the locked OpenCV 5.0.0 imgproc contract: larger apertures
        // are CV_8U-only). Rescaling to UInt8 would silently destroy the
        // values, so larger kernels run an EXACT windowed selection median
        // in float32 instead: BORDER_REPLICATE like cv::medianBlur, NaN
        // taps excluded, all-NaN windows NaN, even valid counts take the
        // mean of the two central order statistics. Memory is one k×k tap
        // buffer (≤ 101² floats) per tile (neighborhoodRadius streams this
        // path); cost is O(k²) selection per pixel.
        medianLargeKernel32F(srcDst, kernelSize);
        return;
    }
    cv::Mat mask;
    cv::compare(srcDst, srcDst, mask, cv::CMP_EQ);
    const MaskPixelArea pixels = maskPixelArea(mask);
    if (!pixels.fitsInInt || cv::countNonZero(mask) < pixels.area) {
        cv::Mat clean = srcDst.clone();
        clean.setTo(0.0f, ~mask);
        cv::medianBlur(clean, srcDst, kernelSize);
        srcDst.setTo(std::numeric_limits<float>::quiet_NaN(), ~mask);
    } else {
        cv::medianBlur(srcDst, srcDst, kernelSize);
    }
}

// ---------- Sobel ----------

Json::Value OpenCvSobelOperator::schema() const {
    return buildSchema(displayName(), description());
}

Json::Value OpenCvSobelOperator::metadata() const {
    Json::Value meta = RSOperator::metadata();
    meta["tags"].append("opencv");
    meta["tags"].append("edge");
    meta["tags"].append("sobel");
    meta["purpose"] = "Compute image gradients using the Sobel operator";
    return meta;
}

Json::Value OpenCvSobelOperator::operatorSchemaProperties() const {
    Json::Value props(Json::objectValue);
    props["kernelSize"] = makeIntegerParam("kernelSize", "Sobel kernel size (1, 3, 5, or 7)", 3);
    props["dx"] = makeIntegerParam("dx", "Order of derivative in X direction", 1);
    props["dy"] = makeIntegerParam("dy", "Order of derivative in Y direction", 0);
    return props;
}

int OpenCvSobelOperator::neighborhoodRadius(const Json::Value& params) const {
    // kSize==1 uses a 1x3/3x1 kernel: radius 1.
    return oddKernelRadius(params, "kernelSize", 3);
}

void OpenCvSobelOperator::applyFilter(cv::Mat& srcDst, const Json::Value& params) const {
    const int kernelSize = getInt(params, "kernelSize", 3);
    const int dx = getInt(params, "dx", 1);
    const int dy = getInt(params, "dy", 0);
    if (kernelSize != 1 && kernelSize != 3 && kernelSize != 5 && kernelSize != 7) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "Sobel kernelSize must be 1, 3, 5, or 7");
    }
    if (dx < 0 || dy < 0 || dx + dy <= 0) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "Sobel requires dx + dy > 0 and non-negative orders");
    }

    cv::Mat mask;
    cv::compare(srcDst, srcDst, mask, cv::CMP_EQ);
    const MaskPixelArea pixels = maskPixelArea(mask);
    if (!pixels.fitsInInt || cv::countNonZero(mask) < pixels.area) {
        cv::Mat clean = srcDst.clone();
        clean.setTo(0.0f, ~mask);
        cv::Mat grad;
        cv::Sobel(clean, grad, CV_32F, dx, dy, kernelSize);
        // F-S-operators-opencv-01-02 (#2159): the 0-filled NoData taps
        // polluted every valid pixel inside the kernel window, and the output
        // kept that value. Dilate the invalid mask by the kernel radius so a
        // pixel whose window touched NoData is NoData itself.
        const int radius = std::max(1, kernelSize / 2);
        cv::Mat invalid;
        cv::bitwise_not(mask, invalid);
        cv::Mat dilated;
        cv::dilate(invalid, dilated,
                   cv::getStructuringElement(cv::MORPH_RECT,
                                             cv::Size(2 * radius + 1, 2 * radius + 1)));
        grad.setTo(std::numeric_limits<float>::quiet_NaN(), dilated);
        grad.copyTo(srcDst);
    } else {
        cv::Mat grad;
        cv::Sobel(srcDst, grad, CV_32F, dx, dy, kernelSize);
        grad.copyTo(srcDst);
    }
}

// ---------- Laplacian ----------

Json::Value OpenCvLaplacianOperator::schema() const {
    return buildSchema(displayName(), description());
}

Json::Value OpenCvLaplacianOperator::metadata() const {
    Json::Value meta = RSOperator::metadata();
    meta["tags"].append("opencv");
    meta["tags"].append("edge");
    meta["tags"].append("laplacian");
    meta["purpose"] = "Compute Laplacian second-derivative edges";
    return meta;
}

Json::Value OpenCvLaplacianOperator::operatorSchemaProperties() const {
    Json::Value props(Json::objectValue);
    props["kernelSize"] = makeIntegerParam("kernelSize", "Laplacian kernel size (odd)", 3);
    return props;
}

int OpenCvLaplacianOperator::neighborhoodRadius(const Json::Value& params) const {
    // kSize==1 still uses the 3x3 Laplace kernel: radius 1.
    return oddKernelRadius(params, "kernelSize", 3);
}

void OpenCvLaplacianOperator::applyFilter(cv::Mat& srcDst, const Json::Value& params) const {
    const int kernelSize = getInt(params, "kernelSize", 3);
    if (!isValidKernelSize(kernelSize)) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "kernelSize must be a positive odd integer <= 101");
    }
    cv::Mat mask;
    cv::compare(srcDst, srcDst, mask, cv::CMP_EQ);
    const MaskPixelArea pixels = maskPixelArea(mask);
    if (!pixels.fitsInInt || cv::countNonZero(mask) < pixels.area) {
        cv::Mat clean = srcDst.clone();
        clean.setTo(0.0f, ~mask);
        cv::Mat lap;
        cv::Laplacian(clean, lap, CV_32F, kernelSize);
        // Same rule as Sobel (F-S-operators-opencv-01-02, #2159): a window
        // that touched NoData yields NoData, never a 0-contaminated value.
        const int radius = std::max(1, kernelSize / 2);
        cv::Mat invalid;
        cv::bitwise_not(mask, invalid);
        cv::Mat dilated;
        cv::dilate(invalid, dilated,
                   cv::getStructuringElement(cv::MORPH_RECT,
                                             cv::Size(2 * radius + 1, 2 * radius + 1)));
        lap.setTo(std::numeric_limits<float>::quiet_NaN(), dilated);
        lap.copyTo(srcDst);
    } else {
        cv::Mat lap;
        cv::Laplacian(srcDst, lap, CV_32F, kernelSize);
        lap.copyTo(srcDst);
    }
}

// ---------- Canny ----------

Json::Value OpenCvCannyOperator::schema() const {
    return buildSchema(displayName(), description());
}

Json::Value OpenCvCannyOperator::metadata() const {
    Json::Value meta = RSOperator::metadata();
    meta["tags"].append("opencv");
    meta["tags"].append("edge");
    meta["tags"].append("canny");
    meta["purpose"] = "Detect edges using the Canny algorithm";
    return meta;
}

Json::Value OpenCvCannyOperator::operatorSchemaProperties() const {
    Json::Value props(Json::objectValue);
    props["threshold1"] = makeNumberParam("threshold1", "First threshold for hysteresis", 50.0);
    props["threshold2"] = makeNumberParam("threshold2", "Second threshold for hysteresis", 150.0);
    props["apertureSize"] = makeIntegerParam("apertureSize", "Sobel aperture size (odd)", 3);
    return props;
}

void OpenCvCannyOperator::applyFilter(cv::Mat& srcDst, const Json::Value& params) const {
    const double threshold1 = getDouble(params, "threshold1", 50.0);
    const double threshold2 = getDouble(params, "threshold2", 150.0);
    const int apertureSize = getInt(params, "apertureSize", 3);
    if (!isValidKernelSize(apertureSize)) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "apertureSize must be a positive odd integer <= 101");
    }

    cv::Mat gray;
    if (srcDst.channels() > 1) {
        cv::cvtColor(srcDst, gray, cv::COLOR_BGR2GRAY);
    } else {
        gray = srcDst;
    }

    cv::Mat gray8u;
    double minVal = 0.0, maxVal = 0.0;
    cv::minMaxLoc(gray, &minVal, &maxVal);
    if (maxVal > minVal) {
        gray.convertTo(gray8u, CV_8U, 255.0 / (maxVal - minVal),
                       -minVal * 255.0 / (maxVal - minVal));
    } else {
        gray.convertTo(gray8u, CV_8U);
    }

    cv::Mat edges;
    cv::Canny(gray8u, edges, threshold1, threshold2, apertureSize);
    edges.convertTo(srcDst, CV_32F);
}

} // namespace sicnu::operators::opencv
