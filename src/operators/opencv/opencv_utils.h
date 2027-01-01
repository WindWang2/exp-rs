/***************************************************************************
 * opencv_utils.h  —  GDAL / OpenCV interop helpers for RSOperator
 ***************************************************************************/
#pragma once

#include "operators/framework/bounded_math.h"

#include "data/raster/gdal_dataset_wrapper.h"

#include <opencv2/core.hpp>

#include <functional>
#include <string>
#include <vector>

namespace sicnu::operators::opencv {

/**
 * Reads a single band from a raster file into a CV_32FC1 cv::Mat.
 *
 * @param inputPath  Path to the input raster.
 * @param band       1-based band index.
 * @param errorMessage Optional error message receiver.
 * @return cv::Mat on success, empty Mat on failure.
 */
cv::Mat readRasterBandToMat(const std::string& inputPath,
                            int band,
                            std::string* errorMessage = nullptr);

/**
 * Reads all bands from a raster file into a vector of CV_32FC1 cv::Mat.
 */
std::vector<cv::Mat> readRasterBandsToMats(const std::string& inputPath,
                                           std::string* errorMessage = nullptr);

/**
 * Writes a single-band CV_32FC1 cv::Mat to a GeoTIFF, copying georeferencing
 * from the source raster.
 *
 * @param outputPath Output file path.
 * @param mat        Single-band float image.
 * @param sourcePath Source raster to copy geotransform/projection from.
 * @param errorMessage Optional error message receiver.
 * @return true on success.
 */
bool writeMatToRaster(const std::string& outputPath,
                      const cv::Mat& mat,
                      const std::string& sourcePath,
                      std::string* errorMessage = nullptr);

/**
 * Writes multi-band CV_32FC1 cv::Mats to a GeoTIFF, copying georeferencing
 * from the source raster.
 */
bool writeMatsToRaster(const std::string& outputPath,
                       const std::vector<cv::Mat>& mats,
                       const std::string& sourcePath,
                       std::string* errorMessage = nullptr);

/**
 * Reads, filters, and writes one band at a time. Peak pixel memory is one
 * band (plus the filter's own temporaries), not the whole stack. @p filter
 * receives a 0-based band index, the band count, and that band's CV_32FC1
 * image with the same NoData-to-NaN masking as readRasterBandsToMats.
 * Output NoData matches writeMatsToRaster. The filter may throw; a failure
 * removes the partial output.
 */
bool filterBandsToRaster(const std::string& outputPath,
                         const std::string& sourcePath,
                         const std::function<void(int, int, cv::Mat&)>& filter,
                         int* bandCount,
                         std::string* errorMessage = nullptr,
                         bool* sourceReadFailed = nullptr);

/**
 * Returns the number of bands in the raster, or 0 on failure.
 */
int rasterBandCount(const std::string& inputPath);

/**
 * Validates that a kernel size is a positive odd integer within the
 * documented window-filter ceiling. #1044: the kernel radius becomes the
 * streaming halo and sizes the halo buffer, so a kernel above kMaxKernelPx
 * is refused before any allocation (the ceiling mirrors the repository's own
 * [3, 101] spatial-window clamp — no scientific use beyond it).
 */
bool isValidKernelSize(int kernelSize, std::int64_t maxPx = kMaxKernelPx);

} // namespace sicnu::operators::opencv
