// src/processing/gdal/gdal_dataset_wrapper.cpp — GDAL C API wrapper
#include "data/raster/gdal_dataset_wrapper.h"
#include "processing/gdal/staged_raster_output.h"

#include <gdal.h>
#include <cpl_error.h>
#include <cpl_string.h>
#include <QFile>
#include <QDebug>
#include <QString>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>

#include "qgsdatasourceresolver.h"
#include "runtime/observability/fault_point.h"

#ifdef _WIN32
#include "platform/portable.h"
#include <ogr_srs_api.h>
#endif

// OpenCV is an optional dependency of sicnu_processing; only the core header
// is needed for the nested-parallelism cap below (#692).
#if defined(__has_include)
#  if __has_include(<opencv2/core.hpp>)
#    include <opencv2/core.hpp>
#    define SICNU_HAVE_OPENCV_CORE 1
#  endif
#endif

namespace {

#ifdef _WIN32
void configureBundledProjResources()
{
    // The desktop registers GDAL before QApplication exists. Resolve the
    // installed resource directory with the wide Windows API.
    std::wstring executable(32768, L'\0');
    const auto capacity = static_cast<DWORD>(executable.size());
    const DWORD length = ::GetModuleFileNameW(nullptr, executable.data(), capacity);
    if (length == 0 || length >= capacity)
        return;
    executable.resize(length);
    const auto directory = (std::filesystem::path(executable).parent_path()
                            / "../share/proj").lexically_normal();
    using sicnu::portable::nativeFilePathFromUtf8;
    using sicnu::portable::pathToUtf8;
    std::error_code error;
    if (!std::filesystem::is_regular_file(nativeFilePathFromUtf8(pathToUtf8(directory / "proj.db")), error))
        return;

    auto configured = sicnu::portable::envUtf8("PROJ_DATA");
    if (configured.empty())
        configured = sicnu::portable::envUtf8("PROJ_LIB");
    CPLStringList paths;
    for (const auto &entry : QString::fromStdString(configured).split(u';', Qt::SkipEmptyParts))
        paths.AddString(entry.toUtf8().constData());
    paths.AddString(pathToUtf8(directory).c_str());
    // GDAL's native PROJ contexts expect UTF-8. Its narrow environment
    // lookup can turn a valid Unicode installation path into unusable bytes.
    OSRSetPROJSearchPaths(paths.List());
}
#endif

#if defined(SICNU_HAVE_OPENCV_CORE)
// Nested-parallelism cap (#692): operators and dialog compute run on
// JobEngine's own worker pool (2-4 threads); OpenCV's internal pool must not
// add another idealThreadCount() threads per running job. Defaults to
// single-threaded OpenCV; set SICNU_CV_NUM_THREADS=<n> to restore a bounded
// internal pool.
void capOpenCvThreads()
{
    const QString raw = qEnvironmentVariable("SICNU_CV_NUM_THREADS");
    bool ok = false;
    int threads = raw.toInt(&ok);
    if (!ok || threads < 1 || threads > 256)
        threads = 1;
    cv::setNumThreads(threads);
}
#else
void capOpenCvThreads() {}
#endif

} // anonymous namespace

// Ensure GDAL drivers are registered (once per process, thread-safe).
// Also applies the process-wide nested-parallelism cap (#692): see
// capOpenCvThreads() above. Called by the app/CLI/MCP entry points and lazily
// by operators — whichever runs first wins.
void ensureGdalInit()
{
    static std::once_flag flag;
    std::call_once(flag, []() {
#ifdef _WIN32
        configureBundledProjResources();
#endif
        GDALAllRegister();
        capOpenCvThreads();
    });
}

GdalDatasetWrapper::GdalDatasetWrapper() = default;

GdalDatasetWrapper::~GdalDatasetWrapper() { close(); }

GdalDatasetWrapper::GdalDatasetWrapper(GdalDatasetWrapper &&other) noexcept
    : m_dataset(other.m_dataset)
    , m_lastError(std::move(other.m_lastError))
{
    // The last error travels with the dataset: open()/create() write it before
    // any failure, and a moved-to wrapper whose lastError() silently returned
    // empty would drop the diagnostic the caller is about to report.
    other.m_dataset = nullptr;
    other.m_lastError.clear();
}

GdalDatasetWrapper &GdalDatasetWrapper::operator=(GdalDatasetWrapper &&other) noexcept
{
    if (this != &other) {
        close();
        m_dataset = other.m_dataset;
        m_lastError = std::move(other.m_lastError);
        other.m_dataset = nullptr;
        other.m_lastError.clear();
    }
    return *this;
}

bool GdalDatasetWrapper::open(const QString &path)
{
    ensureGdalInit();

    close();
    m_lastError.clear();

    // file:// sources are checked and opened through their local mapping (#1467).
    const QString resolvedPath = QgsDataSourceResolver::localPath( path );
    if ( QgsDataSourceResolver::requiresLocalExistenceCheck( path ) && !QFile::exists( resolvedPath ) )
    {
        m_lastError = QStringLiteral( "File not found: %1" ).arg( path );
        return false;
    }

    m_dataset = GDALOpen(resolvedPath.toUtf8().constData(), GA_ReadOnly);
    if (!m_dataset) {
        const char *msg = CPLGetLastErrorMsg();
        m_lastError = msg ? QString::fromUtf8(msg) : QStringLiteral("Unknown GDAL error");
        return false;
    }
    return true;
}

void GdalDatasetWrapper::close()
{
    if (m_dataset) {
        CPLErrorReset();
        GDALClose(static_cast<GDALDatasetH>(m_dataset));
        if ( CPLGetLastErrorType() == CE_Failure )
        {
            qWarning() << "GdalDatasetWrapper::close flush error:" << CPLGetLastErrorMsg();
            CPLErrorReset();
        }
        m_dataset = nullptr;
    }
}

bool GdalDatasetWrapper::closeWithError( QString *errorMessage )
{
    if ( !m_dataset )
        return true;
    CPLErrorReset();
    GDALClose( static_cast<GDALDatasetH>( m_dataset ) );
    m_dataset = nullptr;
    // Verification fault matrix: arm "gdal_wrapper.close_flush" to inject a
    // real CPL failure after GDALClose, driving the production check below
    // down its real failure branch (test-only arming; disabled = one atomic
    // load).
    if ( SICNU_FAULT_POINT( "gdal_wrapper.close_flush" ) )
        CPLError( CE_Failure, CPLE_AppDefined,
                  "gdal_wrapper: injected close-time flush failure" );
    if ( CPLGetLastErrorType() == CE_Failure )
    {
        if ( errorMessage )
            *errorMessage = QString::fromUtf8( CPLGetLastErrorMsg() );
        CPLErrorReset();
        return false;
    }
    return true;
}

bool closeDatasetFailClosed(GDALDatasetH dataset, QString *errorMessage)
{
    if (!dataset)
        return true;
    CPLErrorReset();
    GDALClose(dataset);
    if ( SICNU_FAULT_POINT( "gdal_wrapper.close_flush" ) )
        CPLError( CE_Failure, CPLE_AppDefined,
                  "gdal_wrapper: injected close-time flush failure" );
    if ( CPLGetLastErrorType() == CE_Failure )
    {
        if ( errorMessage )
            *errorMessage = QString::fromUtf8( CPLGetLastErrorMsg() );
        CPLErrorReset();
        return false;
    }
    return true;
}

bool GdalDatasetWrapper::isValid() const
{
    return m_dataset != nullptr;
}

void *GdalDatasetWrapper::dataset() const
{
    return m_dataset;
}

bool GdalDatasetWrapper::create(const QString &path, int width, int height, int bandCount,
                                int dtype, const std::array<double, 6> &geoTransform,
                                const QString &projection, QString *errorMessage)
{
    close();
    m_lastError.clear();

    if (width <= 0 || height <= 0 || bandCount <= 0) {
        m_lastError = QStringLiteral("Invalid raster dimensions or band count");
        if (errorMessage) *errorMessage = m_lastError;
        return false;
    }

    ensureGdalInit();
    GDALDriverH driver = GDALGetDriverByName("GTiff");
    if (!driver) {
        m_lastError = QStringLiteral("GeoTIFF driver not available");
        if (errorMessage) *errorMessage = m_lastError;
        return false;
    }

    char **opts = nullptr;
    opts = CSLSetNameValue(opts, "COMPRESS", "LZW");
    if (width >= 256 && height >= 256) {
        opts = CSLSetNameValue(opts, "TILED", "YES");
        opts = CSLSetNameValue(opts, "BLOCKXSIZE", "256");
        opts = CSLSetNameValue(opts, "BLOCKYSIZE", "256");
    }
    // EN-07-F09: GDALCreate truncates the destination before the geotransform
    // or projection setter can fail. Stage beside the target and publish
    // only after those setters succeed, so a failure leaves the previous file.
    auto staged = sicnu::processing::makeStagedRasterOutput( path, errorMessage );
    if ( !staged )
    {
        CSLDestroy( opts );
        m_lastError = ( errorMessage && !errorMessage->isEmpty() )
                          ? *errorMessage
                          : QStringLiteral( "Failed to stage output: %1" ).arg( path );
        if ( errorMessage )
            *errorMessage = m_lastError;
        return false;
    }
    GDALDatasetH ds = GDALCreate(driver, staged->stagedPath().toUtf8().constData(),
                                 width, height, bandCount,
                                 static_cast<GDALDataType>(dtype), opts);
    CSLDestroy(opts);
    if (!ds) {
        const char *msg = CPLGetLastErrorMsg();
        m_lastError = msg ? QString::fromUtf8(msg)
                          : QStringLiteral("Failed to create output file: %1").arg(path);
        if (errorMessage) *errorMessage = m_lastError;
        return false;
    }

    if (GDALSetGeoTransform(ds, const_cast<double*>(geoTransform.data())) != CE_None) {
        m_lastError = QStringLiteral("Failed to write geotransform");
        if (errorMessage) *errorMessage = m_lastError;
        GDALClose(ds);
        return false;
    }
    if (!projection.isEmpty() && GDALSetProjection(ds, projection.toUtf8().constData()) != CE_None) {
        m_lastError = QStringLiteral("Failed to write projection");
        if (errorMessage) *errorMessage = m_lastError;
        GDALClose(ds);
        return false;
    }
    if ( !closeDatasetFailClosed( ds, &m_lastError ) )
    {
        if ( errorMessage )
            *errorMessage = m_lastError;
        return false;
    }
    QString publishError;
    if ( !staged->publish( &publishError ) )
    {
        m_lastError = publishError;
        if ( errorMessage )
            *errorMessage = publishError;
        return false;
    }
    m_dataset = GDALOpen( path.toUtf8().constData(), GA_Update );
    if ( !m_dataset )
    {
        const char *msg = CPLGetLastErrorMsg();
        m_lastError = msg ? QString::fromUtf8( msg )
                          : QStringLiteral( "Failed to reopen output: %1" ).arg( path );
        if ( errorMessage )
            *errorMessage = m_lastError;
        return false;
    }
    return true;
}

int GdalDatasetWrapper::width() const
{
    if (!m_dataset) return 0;
    return GDALGetRasterXSize(static_cast<GDALDatasetH>(m_dataset));
}

int GdalDatasetWrapper::height() const
{
    if (!m_dataset) return 0;
    return GDALGetRasterYSize(static_cast<GDALDatasetH>(m_dataset));
}

int GdalDatasetWrapper::bandCount() const
{
    if (!m_dataset) return 0;
    return GDALGetRasterCount(static_cast<GDALDatasetH>(m_dataset));
}

QString GdalDatasetWrapper::driverName() const
{
    if (!m_dataset) return {};
    GDALDriverH driver = GDALGetDatasetDriver(static_cast<GDALDatasetH>(m_dataset));
    if (!driver) return {};
    return QString::fromUtf8(GDALGetDriverShortName(driver));
}

QString GdalDatasetWrapper::projection() const
{
    if (!m_dataset) return {};
    const char *ref = GDALGetProjectionRef(static_cast<GDALDatasetH>(m_dataset));
    return ref ? QString::fromUtf8(ref) : QString();
}

std::array<double, 6> GdalDatasetWrapper::geoTransform() const
{
    std::array<double, 6> gt = {};
    if (m_dataset) {
        GDALGetGeoTransform(static_cast<GDALDatasetH>(m_dataset), gt.data());
    }
    return gt;
}

bool GdalDatasetWrapper::hasGeoTransform() const
{
    if (!m_dataset)
        return false;
    std::array<double, 6> gt = {};
    return GDALGetGeoTransform(static_cast<GDALDatasetH>(m_dataset), gt.data()) == CE_None;
}

bool GdalDatasetWrapper::readBandData(int bandNum, float *buffer, int dstWidth, int dstHeight) const
{
    if (!m_dataset || bandNum < 1 || bandNum > bandCount() || !buffer)
        return false;

    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band)
        return false;

    CPLErr err = GDALRasterIO(band, GF_Read,
                              0, 0, GDALGetRasterBandXSize(band), GDALGetRasterBandYSize(band),
                              buffer, dstWidth, dstHeight, GDT_Float32,
                              0, 0);
    return err == CE_None;
}

bool GdalDatasetWrapper::readBandMasked(int bandNum, float *buffer, int dstWidth, int dstHeight) const
{
    if (!readBandData(bandNum, buffer, dstWidth, dstHeight))
        return false;

    const size_t n = static_cast<size_t>(dstWidth) * static_cast<size_t>(dstHeight);
    bool hasNodata = false;
    const double nd = bandNoDataValue(bandNum, &hasNodata);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    if (hasNodata && std::isfinite(nd)) {
        // Float-space compare: matches large sentinels (-3.4e38) exactly where
        // a double-space absolute tolerance never would (#444).
        const float ndF = static_cast<float>(nd);
        for (size_t i = 0; i < n; ++i) {
            const float v = buffer[i];
            if (!std::isfinite(v) || v == ndF)
                buffer[i] = nan;
        }
    } else {
        // No (finite) declared sentinel: still normalize non-finite pixels to
        // NaN so statistics and kernels see a single missing-value convention.
        for (size_t i = 0; i < n; ++i) {
            if (!std::isfinite(buffer[i]))
                buffer[i] = nan;
        }
    }
    return true;
}

bool GdalDatasetWrapper::readBandWindow(int bandNum, int xOff, int yOff,
                                        int srcWidth, int srcHeight, float *buffer) const
{
    if (!m_dataset || bandNum < 1 || bandNum > bandCount() || !buffer)
        return false;
    if (srcWidth <= 0 || srcHeight <= 0 || xOff < 0 || yOff < 0)
        return false;

    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band)
        return false;

    const int bw = GDALGetRasterBandXSize(band);
    const int bh = GDALGetRasterBandYSize(band);
    if (xOff >= bw || yOff >= bh)
        return false;

    // Pad out-of-raster regions with the band's NoData (NaN when unset) instead
    // of leaving them uninitialized / zero-filled: zero is a real pixel value
    // for DN imagery and silently corrupts downstream statistics.
    // Interior windows skip the fill entirely — GDALRasterIO below overwrites
    // every pixel of the window, so there the pre-fill is redundant work on
    // the hot path of tile/row-block streams over large rasters.
    bool hasNodata = false;
    const double nd = bandNoDataValue( bandNum, &hasNodata );
    const float pad = hasNodata ? static_cast<float>( nd )
                                : std::numeric_limits<float>::quiet_NaN();
    const int clampedWidth = (std::min)(srcWidth, bw - xOff);
    const int clampedHeight = (std::min)(srcHeight, bh - yOff);

    if ( clampedWidth < srcWidth || clampedHeight < srcHeight )
        std::fill( buffer, buffer + static_cast<size_t>( srcWidth ) * srcHeight, pad );

    CPLErr err = GDALRasterIO(band, GF_Read,
                              xOff, yOff, clampedWidth, clampedHeight,
                              buffer, clampedWidth, clampedHeight, GDT_Float32,
                              sizeof(float), static_cast<GSpacing>(srcWidth) * sizeof(float));
    return err == CE_None;
}

bool GdalDatasetWrapper::readWindowBip(const std::vector<int> &bands, int xOff, int yOff,
                                       int srcWidth, int srcHeight, float *bipBuffer) const
{
    if (!m_dataset || bands.empty() || !bipBuffer)
        return false;
    if (srcWidth <= 0 || srcHeight <= 0 || xOff < 0 || yOff < 0)
        return false;

    const int totalBands = bandCount();
    for (int b : bands) {
        if (b < 1 || b > totalBands)
            return false;
    }

    const int bw = width();
    const int bh = height();
    if (xOff >= bw || yOff >= bh)
        return false;

    const int nBands = static_cast<int>(bands.size());
    const size_t totalFloats = static_cast<size_t>(srcWidth) * srcHeight * nBands;

    const int clampedWidth = (std::min)(srcWidth, bw - xOff);
    const int clampedHeight = (std::min)(srcHeight, bh - yOff);

    // NaN pre-fill only when the window actually clamps (see readBandWindow):
    // interior windows are fully overwritten by GDALDatasetRasterIO below, so
    // filling them is redundant traffic on the multi-band tile-stream hot path.
    if ( clampedWidth < srcWidth || clampedHeight < srcHeight )
        std::fill(bipBuffer, bipBuffer + totalFloats, std::numeric_limits<float>::quiet_NaN());

    CPLErr err = GDALDatasetRasterIO(
        static_cast<GDALDatasetH>(m_dataset), GF_Read,
        xOff, yOff, clampedWidth, clampedHeight,
        bipBuffer, clampedWidth, clampedHeight, GDT_Float32,
        nBands, const_cast<int *>(bands.data()),
        /* nPixelSpace */ sizeof(float) * nBands,
        /* nLineSpace  */ static_cast<GSpacing>(srcWidth) * sizeof(float) * nBands,
        /* nBandSpace  */ sizeof(float)
    );

    return err == CE_None;
}

bool GdalDatasetWrapper::readBandWindowScaled(int bandNum, int xOff, int yOff,
                                              int srcWidth, int srcHeight, float *buffer,
                                              int bufWidth, int bufHeight, float nodata) const
{
    if (!m_dataset || bandNum < 1 || bandNum > bandCount() || !buffer)
        return false;
    if (srcWidth <= 0 || srcHeight <= 0 || bufWidth <= 0 || bufHeight <= 0)
        return false;

    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band)
        return false;

    const int bw = GDALGetRasterBandXSize(band);
    const int bh = GDALGetRasterBandYSize(band);

    // Pre-fill so out-of-raster regions (edge tiles) read as NoData.
    std::fill( buffer, buffer + static_cast<size_t>( bufWidth ) * bufHeight, nodata );

    const int srcX0 = std::max( 0, xOff );
    const int srcX1 = std::min( bw, xOff + srcWidth );
    const int srcY0 = std::max( 0, yOff );
    const int srcY1 = std::min( bh, yOff + srcHeight );

    if ( srcX1 <= srcX0 || srcY1 <= srcY0 )
        return true;

    const int validSrcW = srcX1 - srcX0;
    const int validSrcH = srcY1 - srcY0;

    if ( srcX0 == xOff && srcY0 == yOff && validSrcW == srcWidth && validSrcH == srcHeight )
    {
        GDALRasterIOExtraArg extra;
        INIT_RASTERIO_EXTRA_ARG( extra );
        extra.eResampleAlg = GRIORA_Bilinear;
        CPLErr err = GDALRasterIOEx( band, GF_Read,
                                     xOff, yOff, srcWidth, srcHeight,
                                     buffer, bufWidth, bufHeight, GDT_Float32,
                                     0, 0, &extra );
        return err == CE_None;
    }

    const double scaleX = static_cast<double>( bufWidth ) / srcWidth;
    const double scaleY = static_cast<double>( bufHeight ) / srcHeight;

    int dstX0 = static_cast<int>( std::round( ( srcX0 - xOff ) * scaleX ) );
    int dstY0 = static_cast<int>( std::round( ( srcY0 - yOff ) * scaleY ) );
    int dstX1 = static_cast<int>( std::round( ( srcX1 - xOff ) * scaleX ) );
    int dstY1 = static_cast<int>( std::round( ( srcY1 - yOff ) * scaleY ) );

    dstX0 = std::clamp( dstX0, 0, bufWidth );
    dstX1 = std::clamp( dstX1, dstX0, bufWidth );
    dstY0 = std::clamp( dstY0, 0, bufHeight );
    dstY1 = std::clamp( dstY1, dstY0, bufHeight );

    const int validBufW = dstX1 - dstX0;
    const int validBufH = dstY1 - dstY0;

    if ( validBufW <= 0 || validBufH <= 0 )
        return true;

    float *dstPtr = buffer + static_cast<size_t>( dstY0 ) * bufWidth + dstX0;
    GDALRasterIOExtraArg extra2;
    INIT_RASTERIO_EXTRA_ARG( extra2 );
    extra2.eResampleAlg = GRIORA_Bilinear;
    CPLErr err = GDALRasterIOEx( band, GF_Read,
                                 srcX0, srcY0, validSrcW, validSrcH,
                                 dstPtr, validBufW, validBufH, GDT_Float32,
                                 sizeof( float ), static_cast<GSpacing>( sizeof( float ) * bufWidth ), &extra2 );
    return err == CE_None;
}

bool GdalDatasetWrapper::writeBandWindow(int bandNum, int xOff, int yOff,
                                         int srcWidth, int srcHeight,
                                         const float *buffer) const
{
    if (!m_dataset || bandNum < 1 || bandNum > bandCount() || !buffer)
        return false;
    if (srcWidth <= 0 || srcHeight <= 0 || xOff < 0 || yOff < 0)
        return false;

    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band)
        return false;

    const int bw = GDALGetRasterBandXSize(band);
    const int bh = GDALGetRasterBandYSize(band);
    if (xOff >= bw || yOff >= bh)
        return false;

    const int originalWidth = srcWidth;
    const int clampedWidth = (std::min)(srcWidth, bw - xOff);
    const int clampedHeight = (std::min)(srcHeight, bh - yOff);

    CPLErr err = GDALRasterIO(band, GF_Write,
                              xOff, yOff, clampedWidth, clampedHeight,
                              const_cast<float *>(buffer), clampedWidth, clampedHeight, GDT_Float32,
                              sizeof(float), static_cast<GSpacing>(originalWidth) * sizeof(float));
    return err == CE_None;
}

int GdalDatasetWrapper::bandDataType(int bandNum) const
{
    if (!m_dataset || bandNum < 1 || bandNum > bandCount())
        return 0; // GDT_Unknown
    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band)
        return 0;
    return static_cast<int>(GDALGetRasterDataType(band));
}

bool GdalDatasetWrapper::readBandDataNative(int bandNum, void *buffer, int dstWidth, int dstHeight) const
{
    if (!m_dataset || bandNum < 1 || bandNum > bandCount() || !buffer)
        return false;

    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band)
        return false;

    // Native type: no conversion, so the payload matches the on-disk dtype
    // and the Python side can mount it as the same numpy dtype.
    const GDALDataType eType = GDALGetRasterDataType(band);
    CPLErr err = GDALRasterIO(band, GF_Read,
                              0, 0, GDALGetRasterBandXSize(band), GDALGetRasterBandYSize(band),
                              buffer, dstWidth, dstHeight, eType,
                              0, 0);
    return err == CE_None;
}

bool GdalDatasetWrapper::readBandWindowNative(int bandNum, int xOff, int yOff,
                                              int srcWidth, int srcHeight, void *buffer) const
{
    if (!m_dataset || bandNum < 1 || bandNum > bandCount() || !buffer)
        return false;
    if (srcWidth <= 0 || srcHeight <= 0 || xOff < 0 || yOff < 0)
        return false;
    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band)
        return false;
    const GDALDataType eType = GDALGetRasterDataType(band);
    const int bw = GDALGetRasterBandXSize(band);
    const int bh = GDALGetRasterBandYSize(band);
    if (xOff >= bw || yOff >= bh)
        return false;
    const int clampedW = std::min(srcWidth, bw - xOff);
    const int clampedH = std::min(srcHeight, bh - yOff);
    const size_t elemSize = static_cast<size_t>(GDALGetDataTypeSizeBytes(eType));
    if (elemSize == 0)
        return false;
    // Pad out-of-raster with zeros (native type) — caller will handle nodata
    std::memset(buffer, 0, static_cast<size_t>(srcWidth) * srcHeight * elemSize);
    CPLErr err = GDALRasterIO(band, GF_Read,
                              xOff, yOff, clampedW, clampedH,
                              buffer, clampedW, clampedH, eType,
                              elemSize, static_cast<GSpacing>(srcWidth) * elemSize);
    return err == CE_None;
}

bool GdalDatasetWrapper::readPixel(int bandNum, int x, int y, float *value) const
{
    if (!m_dataset || bandNum < 1 || bandNum > bandCount() || !value)
        return false;

    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band)
        return false;

    CPLErr err = GDALRasterIO(band, GF_Read,
                              x, y, 1, 1,
                              value, 1, 1, GDT_Float32,
                              0, 0);
    return err == CE_None;
}

double GdalDatasetWrapper::bandNoDataValue(int bandNum, bool *hasNodata) const
{
    if (!m_dataset || bandNum < 1 || bandNum > bandCount()) {
        if (hasNodata) *hasNodata = false;
        return 0.0;
    }

    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band) {
        if (hasNodata) *hasNodata = false;
        return 0.0;
    }

    int hasNodataInt = 0;
    double nodata = GDALGetRasterNoDataValue(band, &hasNodataInt);
    if (hasNodata) *hasNodata = (hasNodataInt != 0);
    return nodata;
}

bool GdalDatasetWrapper::setBandNoDataValue(int bandNum, double nodata) const
{
    if (!m_dataset || bandNum < 1 || bandNum > bandCount())
        return false;

    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band)
        return false;

    return GDALSetRasterNoDataValue(band, nodata) == CE_None;
}

QString GdalDatasetWrapper::bandDescription(int bandNum) const
{
    if (!m_dataset || bandNum < 1 || bandNum > bandCount())
        return {};

    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band)
        return {};

    const char *desc = GDALGetDescription(band);
    return (desc && desc[0]) ? QString::fromUtf8(desc) : QString();
}

QString GdalDatasetWrapper::bandMetadataItem(int bandNum, const char *item) const
{
    if (!m_dataset || !item || !item[0] || bandNum < 1 || bandNum > bandCount())
        return {};

    GDALRasterBandH band = GDALGetRasterBand(static_cast<GDALDatasetH>(m_dataset), bandNum);
    if (!band)
        return {};

    const char *value = GDALGetMetadataItem(band, item, nullptr);
    return (value && value[0]) ? QString::fromUtf8(value) : QString();
}

QString GdalDatasetWrapper::lastError() const
{
    return m_lastError;
}

// --- Free function: createOutputTiff ---

GDALDatasetH createOutputTiff(const QString &path,
                               int width, int height, int bandCount,
                               int dtype,
                               const std::array<double, 6> &geoTransform,
                               const QString &projection,
                               QString *errorMessage)
{
    ensureGdalInit();

    GDALDriverH driver = GDALGetDriverByName("GTiff");
    if (!driver) {
        if (errorMessage) *errorMessage = QStringLiteral("GeoTIFF driver not available");
        return nullptr;
    }

    char **opts = nullptr;
    opts = CSLSetNameValue(opts, "COMPRESS", "LZW");
    if (width >= 256 && height >= 256) {
        opts = CSLSetNameValue(opts, "TILED", "YES");
        opts = CSLSetNameValue(opts, "BLOCKXSIZE", "256");
        opts = CSLSetNameValue(opts, "BLOCKYSIZE", "256");
    }

    GDALDatasetH ds = GDALCreate(driver, path.toUtf8().constData(),
                                  width, height, bandCount, static_cast<GDALDataType>(dtype), opts);
    CSLDestroy(opts);

    if (!ds) {
        const char *msg = CPLGetLastErrorMsg();
        if (errorMessage) {
            *errorMessage = msg ? QString::fromUtf8(msg)
                                : QStringLiteral("Failed to create output file: %1").arg(path);
        }
        return nullptr;
    }

    // Check the setters (#634): a failed georeference write silently produced
    // an unpositioned raster that "opened fine".
    // Check the setters (#634): a failed georeference write silently produced
    // an unpositioned raster that "opened fine". The dataset and the file it
    // already created must be dropped, not returned to a caller that only
    // tests for a null handle (F-S-processing-gdal-01-01 / R1-processing-P2-38).
    if (GDALSetGeoTransform(ds, const_cast<double *>(geoTransform.data())) != CE_None) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Failed to set geotransform on %1").arg(path);
        GDALClose(ds);
        VSIUnlink(path.toUtf8().constData());
        return nullptr;
    }
    if (!projection.isEmpty()
        && GDALSetProjection(ds, projection.toUtf8().constData()) != CE_None) {
        if (errorMessage)
            *errorMessage = QStringLiteral("Failed to set projection on %1").arg(path);
        GDALClose(ds);
        VSIUnlink(path.toUtf8().constData());
        return nullptr;
    }

    return ds;
}

// --- Free function: extractGeoInfo ---

GeoInfo extractGeoInfo(GDALDatasetH ds)
{
    GeoInfo info;
    if (!ds) return info;

    GDALGetGeoTransform(ds, info.geoTransform.data());
    const char *proj = GDALGetProjectionRef(ds);
    info.projection = proj ? QString::fromUtf8(proj) : QString();

    return info;
}

// --- Free function: writeGdalOutput ---

bool writeGdalOutput(const QString &outputPath, int width, int height,
                     const std::vector<std::vector<float>> &bands,
                     const std::array<double, 6> &geoTransform,
                     const QString &projection,
                     QString *errorMessage,
                     std::optional<double> nodata)
{
    if (bands.empty()) {
        if (errorMessage) *errorMessage = QStringLiteral("No band data to write");
        return false;
    }

    int bandCount = static_cast<int>(bands.size());

    GDALDatasetH ds = createOutputTiff(outputPath, width, height, bandCount,
                                        GDT_Float32, geoTransform, projection, errorMessage);
    if (!ds) return false;

    // Any failure past this point must not leave a truncated output at the
    // caller's path looking like a result (#647).
    struct FileCleanup {
        QString path;
        bool committed = false;
        ~FileCleanup() { if (!committed) QFile::remove(path); }
    } cleanup{ outputPath, false };

    for (int b = 0; b < bandCount; ++b) {
        GDALRasterBandH dstBand = GDALGetRasterBand(ds, b + 1);
        if (!dstBand) {
            if (errorMessage) *errorMessage = QStringLiteral("Failed to get output band %1").arg(b + 1);
            GDALClose(ds);
            return false;
        }
        if (nodata.has_value()) {
            GDALSetRasterNoDataValue(dstBand, *nodata);
        }
        CPLErr err = GDALRasterIO(dstBand, GF_Write, 0, 0, width, height,
                                   const_cast<float *>(bands[b].data()),
                                   width, height, GDT_Float32, 0, 0);
        if (err != CE_None) {
            const char *msg = CPLGetLastErrorMsg();
            if (errorMessage) {
                *errorMessage = msg ? QString::fromUtf8(msg)
                                    : QStringLiteral("Failed to write band %1").arg(b + 1);
            }
            GDALClose(ds);
            return false;
        }
    }

    CPLErrorReset();
    if ( GDALFlushCache(ds) != CE_None || CPLGetLastErrorType() == CE_Failure )
    {
        const char *msg = CPLGetLastErrorMsg();
        if (errorMessage) *errorMessage = msg ? QString::fromUtf8(msg) : QStringLiteral("Flush failed");
        GDALClose(ds);
        if ( CPLGetLastErrorType() == CE_Failure )
            CPLErrorReset();
        return false;
    }
    CPLErrorReset();
    GDALClose(ds);
    if ( CPLGetLastErrorType() == CE_Failure )
    {
        const char *msg = CPLGetLastErrorMsg();
        if (errorMessage) *errorMessage = msg ? QString::fromUtf8(msg) : QStringLiteral("Close failed");
        CPLErrorReset();
        return false;
    }
    cleanup.committed = true;
    return true;
}
