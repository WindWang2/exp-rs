// rs_post_process.h — Classification post-process pure operators.
//
// Sieve / majority filter / clump / recode on integer class-label rasters
// (cv::Mat CV_32S preferred, CV_8U accepted). File helpers use GDAL for
// load/save and polygonize. No GUI dependencies.
//
// NOTE: loadLabelRaster currently loads the full raster into a contiguous
// cv::Mat. Majority/sieve/clump therefore operate on the entire image in
// memory. For multi-GB label rasters prefer windowed I/O in a future pass;
// majorityFilter supports optional cancel checks so long runs can abort.
#pragma once

#include "qgis_analysis_export.h"

#include "rs_class_def.h"

#include <QHash>
#include <QMap>
#include <QRgb>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <limits>

#include <opencv2/core.hpp>

class QGIS_ANALYSIS_EXPORT RsPostProcess
{
  public:
    /**
     * Remove connected components whose area (pixel count) is strictly less
     * than \a threshold. \a connectedness is 4 or 8. Small components are
     * replaced with the majority label among border neighbors, or original class if none.
     * \a nodataValue is the input raster's declared NoData sentinel (pass
     * loadLabelRaster()'s \c nodataValue; NaN = none). Besides the label-0
     * convention, that sentinel never votes and its components are never
     * rewritten (#700).
     */
    static bool sieve( const cv::Mat &src, cv::Mat &dst, int threshold, int connectedness,
                       QString *err = nullptr,
                       const std::function<bool()> &isCanceled = nullptr,
                       double nodataValue = std::numeric_limits<double>::quiet_NaN() );

    /**
     * Sliding-window mode filter. \a kernelOdd must be odd and ≥ 3 (3/5/7).
     * Output type is CV_32S.
     * Optional \a isCanceled is polled every few rows; returns false with
     * err="Cancelled" when it reports true. Full-image in-memory path
     * (see file note above).
     * \a nodataValue is the input raster's declared NoData sentinel (pass
     * loadLabelRaster()'s \c nodataValue; NaN = none). Besides the label-0
     * convention, that sentinel neither votes nor lets the filter grow
     * classes into it (#700).
     */
    static bool majorityFilter( const cv::Mat &src, cv::Mat &dst, int kernelOdd,
                                QString *err = nullptr,
                                const std::function<bool()> &isCanceled = nullptr,
                                double nodataValue = std::numeric_limits<double>::quiet_NaN() );

    /**
     * Multi-label connected-component labeling (equal class values, 4 or 8
     * connectivity). Output component ids are CV_32S starting at 1, assigned
     * in raster-scan order of each component's first pixel (deterministic
     * across runs).
     * R30-T01 (WP08): optional \a isCanceled is polled during the scan
     * (every 16 rows and inside each component's flood). A raster whose
     * pixel count exceeds the int32 id range (worst case EVERY pixel is its
     * own component — e.g. a 4-connected checkerboard) is REFUSED typed
     * before any pixel access or conversion — ids never wrap and components
     * are never split. Same admission applies to sieve().
     */
    static bool clump( const cv::Mat &src, cv::Mat &dst, int connectedness,
                       QString *err = nullptr,
                       const std::function<bool()> &isCanceled = nullptr );

    /**
     * Remap class ids via \a map. Unmapped values are left unchanged.
     * Output type is CV_32S.
     */
    static bool recode( const cv::Mat &src, cv::Mat &dst, const QMap<int, int> &map,
                        QString *err = nullptr );

    /**
     * Load a single-band label raster via GDAL into CV_32S labels, plus
     * geotransform and WKT projection.
     */
    static bool loadLabelRaster( const QString &path, cv::Mat &labels, double gt[6],
                                 QString &wkt, QString *err = nullptr );
    static bool loadLabelRaster( const QString &path, cv::Mat &labels, double gt[6],
                                 QString &wkt, double *nodataValue, QString *err = nullptr );

    /**
     * Save a single-band label raster (CV_32S or CV_8U) as GeoTIFF (or driver
     * inferred from extension) with optional palette color table.
     *
     * Dtype policy (ADR 0019 S4, consolidated here per ADR 0055): Byte when
     * every label fits 0..255, UInt16 up to 65535, Int32 beyond — labels are
     * never silently clamped. A palette is attached only for Byte output
     * (palette-index semantics). \a nodataValue is written as the GDAL
     * NoData marker when it is not NaN.
     */
    static bool saveLabelRaster( const QString &path, const cv::Mat &labels,
                                 const double gt[6], const QString &wkt,
                                 const QVector<QRgb> &colorTable,
                                 const QStringList &creationOptions,
                                 double nodataValue,
                                 QString *err = nullptr );

    /**
     * GDALPolygonize label raster to vector. Driver chosen by extension:
     * .gpkg → GPKG, otherwise ESRI Shapefile.
     */
    static bool polygonize( const QString &labelRasterPath, const QString &vectorPath,
                            const QString &classField, QString *err = nullptr );

    /**
     * Save class definitions (id, name, color) to sidecar JSON metadata (<rasterPath>.class.json).
     */
    static bool saveClassMetaData( const QString &rasterPath, const QHash<int, RsClassDef> &defs, QString *err = nullptr );

    /**
     * Load class definitions from sidecar JSON metadata (<rasterPath>.class.json).
     */
    static bool loadClassMetaData( const QString &rasterPath, QHash<int, RsClassDef> &outDefs, QString *err = nullptr );
};
