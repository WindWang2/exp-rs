// rs_pixel_rasterizer.h — Phase 10A Task 10.4: rasterize a vector geometry
// to a set of raster pixel indices.
//
// Used by:
//   * RsRoiToolBase subclasses (via main window) to compute the pixel set
//     covered by a drawn ROI (so training samples can be extracted from the
//     source raster).
//   * Later tasks (JM separability, training) that need pixel coverage.
//
// Encoding: each pixel index = row * width + col.
//
// The clipped geometry is burned into a reusable byte buffer with
// GDALRasterizeLayersBuf. Nonzero bytes identify the covered pixels.
#pragma once

#include "qgis_analysis_export.h"
#include "qgsgeometry.h"

#include <QSet>

#include <cstdint>
#include <functional>

class QGIS_ANALYSIS_EXPORT RsPixelRasterizer
{
  public:
    /// Rasterize `geom` against a virtual raster of size W*H with affine
    /// GeoTransform `gt` (6 doubles, GDAL convention). Returns the set of
    /// pixel indices (row * W + col) that the geometry burns into.
    ///
    /// Fail-closed contract (#1056): when \a ok is non-null it is set to
    /// false iff an infrastructure failure prevented computing the coverage
    /// (non-invertible GeoTransform, GDAL driver/dataset creation failure,
    /// WKB decode failure, or failure to allocate, burn or collect a window);
    /// the returned set is then always empty. ok=true
    /// means the returned set is exact, including genuinely empty coverage
    /// (null/empty geometry, or geometry entirely outside the raster
    /// footprint). Callers that train on the coverage MUST pass \a ok and
    /// fail closed when it is false; callers that omit \a ok still receive
    /// the collected set, which is empty on infrastructure failure
    /// (previously such failures went undetected — or, for a mid-scan
    /// RasterIO error, could even yield a corrupt partial set).
    static QSet<quint64> rasterize( const QgsGeometry &geom,
                                    const double gt[6],
                                    int width,
                                    int height,
                                    bool *ok = nullptr );

    /// R30-T01 (WP04): cancellable, bounded-window overload.
    ///
    /// \param isCanceled polled before each burn window, inside
    ///        GDALRasterizeLayersBuf (as the GDAL progress callback) and
    ///        every 64 scanlines. When it returns true the burn stops,
    ///        every GDAL/OGR handle is closed, \a ok (if non-null) is set to
    ///        FALSE (a cancelled burn has no exact coverage — it must never
    ///        read as empty success) and \a cancelled (if non-null) is set
    ///        to true so callers can distinguish cancellation from
    ///        infrastructure failure.
    /// \param maxWindowPixels bounds the buffer allocated for one burn
    ///        window. 0 keeps the single geometry-bbox window (legacy
    ///        footprint); a positive value splits the window into row chunks
    ///        of at most this many pixels (one scanline minimum). Chunks are disjoint and burned
    ///        output equals the single-window burn for every transform the
    ///        equivalence tests pin (north-up, rotated, sheared — GDAL
    ///        rasterizes per pixel-center); under an arbitrary affine GT a
    ///        center lying exactly on a polygon edge can differ by one
    ///        inverse-GT rounding between chunk and single-window inversion.
    static QSet<quint64> rasterize( const QgsGeometry &geom,
                                    const double gt[6],
                                    int width,
                                    int height,
                                    bool *ok,
                                    const std::function<bool()> &isCanceled,
                                    bool *cancelled = nullptr,
                                    qint64 maxWindowPixels = 0 );

    using PixelSink = std::function<bool( quint64 )>;

    /// Streaming counterpart of rasterize(). Each burned pixel is offered to
    /// `sink` once instead of being materialized as a QSet first. A false sink
    /// result aborts collection and yields ok=false (no partial result is
    /// consumed), allowing callers to enforce admission before insertion.
    ///
    /// When @a acceptSinkStop is true, a false sink is a completed prefix:
    /// pixels already delivered stay valid, ok is true, and no further window
    /// is burned. The default keeps the fail-closed admission contract.
    static bool rasterizeEach( const QgsGeometry &geom,
                               const double gt[6],
                               int width,
                               int height,
                               const PixelSink &sink,
                               bool *ok,
                               const std::function<bool()> &isCanceled,
                               bool *cancelled = nullptr,
                               qint64 maxWindowPixels = 0,
                               bool acceptSinkStop = false );

    // -- Test-only failure injection (#1056 regression-test seam) ----------

    /// When non-null, invoked just before rasterizing a window; returning
    /// true forces that call to be treated as failed. Process-global state —
    /// only for single-threaded tests, which must restore the previous value.
    static bool ( *sForceRasterizeGeometriesFailure )();
    /// When non-null, invoked before collecting each scanline;
    /// returning true forces collection to fail. Same
    /// process-global caveats as above.
    static bool ( *sForceRasterIOFailure )();
};
