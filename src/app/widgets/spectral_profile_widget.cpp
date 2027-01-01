// src/app/widgets/spectral_profile_widget.cpp
#include "spectral_profile_widget.h"
#include "core/sicnu_logging.h"
#include "operators/algorithms/spectral_classification.h"

#include <raster/qgsrasterlayer.h>
#include <raster/qgsrasterdataprovider.h>
#include <qgscoordinatetransform.h>
#include <qgsproject.h>

#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QBrush>
#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPolygonF>
#include <QThreadPool>

#include <gdal.h>
#include <gdal_priv.h>
#include <cpl_error.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace
{

/// Shared numeric label formatter for the value labels and the Y-axis labels
/// (kept in one place so the two paint paths cannot drift).
QString formatValue( double v )
{
    if ( std::abs( v ) < 1.0 && v != 0.0 )
        return QString::number( v, 'g', 3 );
    if ( std::abs( v ) >= 1000.0 )
        return QString::number( v, 'f', 0 );
    return QString::number( v, 'g', 5 );
}

/// Bounded worker pool for the widget's off-GUI-thread sampling. A
/// UI-triggered GDAL scan must never ride QThreadPool::globalInstance(): one
/// scene-wide scan used to saturate every global worker and starve canvas
/// rendering (#797), so this pool caps sampling concurrency instead. It is
/// deliberately file-local rather than the shared RsScanPool: this
/// translation unit is also compiled stand-alone, and the requirement here
/// is only that a UI scan never lands on the global pool.
QThreadPool &samplingPool()
{
    static struct Pool
    {
        QThreadPool pool;
        Pool() { pool.setMaxThreadCount( 1 ); }
    } instance;
    return instance.pool;
}

/// Sentinel match for a sampled pixel: compare against the metadata double
/// AND its float round-trip — float bands yield exact doubles of their float
/// values, while a text sentinel like "3.7" parses to a double no float pixel
/// equals exactly (same rule as roi_statistics_widget's cast-to-float).
inline bool isNoDataPixel( double pixelValue, double noDataVal )
{
    return pixelValue == noDataVal
           || pixelValue == static_cast<double>( static_cast<float>( noDataVal ) );
}

/// True when a source string is network-backed (/vsicurl/, /vsis3/, … or a
/// bare URL): every GDAL call on it can cost a network round trip, so its
/// sampling must not run on the GUI thread (#1561). Same rule as
/// project_context.cpp's isRemoteSource(), which guards the legacy
/// QGIS-layer adoption path only.
bool isNetworkSource( const QString &source )
{
    // GDAL network virtual filesystems may also be nested inside a container
    // filesystem (for example /vsizip//vsicurl/...), so test nested remote
    // handlers with contains() rather than only the outer prefix. Archive
    // handlers are included conservatively: even a local archive can make a
    // metadata/pixel read substantially more expensive than an ordinary file.
    static const char *const kNestedHandlers[] = {
        "/vsicurl/", "/vsicurl_streaming/", "/vsis3/", "/vsigs/", "/vsiaz/",
        "/vsioss/", "/vsiswift/", "/vsihdfs/", "/vsige/",
    };
    for ( const char *handler : kNestedHandlers )
    {
        if ( source.contains( QLatin1String( handler ) ) )
            return true;
    }
    return source.startsWith( QLatin1String( "/vsizip/" ) )
        || source.startsWith( QLatin1String( "/vsitar/" ) )
        || source.startsWith( QLatin1String( "ftp://" ) )
        || source.startsWith( QLatin1String( "http://" ) )
        || source.startsWith( QLatin1String( "https://" ) )
        || source.startsWith( QLatin1String( "s3://" ) )
        || source.startsWith( QLatin1String( "gs://" ) );
}

/// Worker-side sampling for network-backed sources: opens its OWN GDAL handle
/// (a dataset must never be shared across threads) and reads one pixel across
/// all bands plus the band description / WAVELENGTH / FWHM metadata. Free
/// function — no QGIS object participates on the worker thread, only plain
/// values cross back. @p layerPoint is already in the layer CRS.
SpectralProfileWidget::ProfileSample sampleProfileGdal( const QString &sourcePath,
                                                        const QgsPointXY &layerPoint )
{
    SpectralProfileWidget::ProfileSample sample;

    GDALDatasetH dataset = GDALOpen( sourcePath.toUtf8().constData(), GA_ReadOnly );
    if ( !dataset )
        return sample;

    double adfGeoTransform[6];
    if ( GDALGetGeoTransform( dataset, adfGeoTransform ) == CE_None
         && std::abs( adfGeoTransform[1] ) >= 1e-12 && std::abs( adfGeoTransform[5] ) >= 1e-12 )
    {
        // North-up affine inverse (world file convention, gt[2] = gt[4] = 0),
        // same pixel mapping as the inline path.
        const double col = ( layerPoint.x() - adfGeoTransform[0] ) / adfGeoTransform[1];
        const double row = ( layerPoint.y() - adfGeoTransform[3] ) / adfGeoTransform[5];
        if ( col >= 0 && col < GDALGetRasterXSize( dataset )
             && row >= 0 && row < GDALGetRasterYSize( dataset ) )
        {
            const int bandCount = GDALGetRasterCount( dataset );
            const int pixelX = static_cast<int>( col );
            const int pixelY = static_cast<int>( row );
            sample.values.resize( bandCount );
            sample.bandLabels.resize( bandCount );
            sample.wavelengths.resize( bandCount );
            sample.fwhm.resize( bandCount );
            for ( int i = 0; i < bandCount; ++i )
            {
                GDALRasterBandH band = GDALGetRasterBand( dataset, i + 1 );

                // Same NoData discipline as the inline path: a sentinel value
                // crosses back as NaN so the GUI thread never plots it.
                int hasNoData = 0;
                const double noDataVal = GDALGetRasterNoDataValue( band, &hasNoData );

                double pixelValue = 0.0;
                if ( GDALRasterIO( band, GF_Read, pixelX, pixelY, 1, 1, &pixelValue, 1, 1,
                                   GDT_Float64, 0, 0 ) == CE_None )
                {
                    sample.values[i] = pixelValue;
                    if ( hasNoData && std::isfinite( noDataVal )
                         && isNoDataPixel( pixelValue, noDataVal ) )
                    {
                        sample.values[i] = std::numeric_limits<double>::quiet_NaN();
                    }
                }
                else
                    sample.values[i] = std::numeric_limits<double>::quiet_NaN();

                const char *desc = GDALGetDescription( band );
                // Empty when the band carries no description: the translated
                // "Band N" fallback is filled in on the GUI thread, so no
                // translation lookup runs on the worker.
                sample.bandLabels[i] = ( desc && desc[0] != '\0' )
                    ? QString::fromUtf8( desc ) : QString();

                // Wavelength-aware X axis: read the band's WAVELENGTH metadata
                // (nm) written by product stacking (ADR 0065); 0 when absent.
                const char *wl = GDALGetMetadataItem( band, "WAVELENGTH", nullptr );
                bool wlOk = false;
                const double wlValue = wl ? QString::fromUtf8( wl ).toDouble( &wlOk ) : 0.0;
                sample.wavelengths[i] = ( wlOk && wlValue > 0.0 ) ? wlValue : 0.0;

                // FWHM metadata (nm), 0 when absent (D1 surface for library
                // matching).
                const char *fwhm = GDALGetMetadataItem( band, "FWHM", nullptr );
                bool fwhmOk = false;
                const double fwhmValue = fwhm ? QString::fromUtf8( fwhm ).toDouble( &fwhmOk ) : 0.0;
                sample.fwhm[i] = ( fwhmOk && fwhmValue > 0.0 ) ? fwhmValue : 0.0;
            }
            sample.ok = true;
        }
    }

    GDALClose( dataset );
    return sample;
}


// Grid lines must read in both light and dark themes: a low-alpha version of
// the palette text color stays a few steps away from the base either way.
static QColor gridLineColor( const QPalette &pal )
{
    QColor c = pal.color( QPalette::Text );
    c.setAlpha( 40 );
    return c;
}

} // namespace

// ── Constructor / Destructor ─────────────────────────────────────────────────

SpectralProfileWidget::SpectralProfileWidget( QWidget *parent )
    : QWidget( parent )
{
    setMinimumSize( 320, 220 );
    setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );

    // Connect to layer removal to clear dangling pointer and close dataset
    connect( QgsProject::instance(), &QgsProject::layerRemoved,
             this, [this]( const QString &layerId ) {
                 if ( !m_rasterLayerId.isEmpty() && m_rasterLayerId == layerId ) {
                     m_rasterLayer = nullptr;
                     m_rasterLayerId.clear();
                     // Drop any sample still in flight for the removed layer:
                     // bumping the generation makes its landing a no-op.
                     ++m_samplingGeneration;
                     closeDataset();
                     clear();
                 }
             } );

    // Network-backed sources are sampled off the GUI thread (#1561): the
    // identify slot that calls setProfile() must not block on network round
    // trips. The sample lands here, on the GUI thread.
    connect( &m_sampler, &QFutureWatcher<ProfileSample>::finished, this, [this] {
        if ( m_sampler.isCanceled() )
        {
            update();
            return;
        }
        // finished() implies the future is done: the result is available.
        const ProfileSample sample = m_sampler.result();
        if ( sample.generation != m_samplingGeneration )
        {
            update(); // superseded by a newer request while in flight
            return;
        }
        landSample( sample );
    } );
}

SpectralProfileWidget::~SpectralProfileWidget()
{
    closeDataset();
}

void SpectralProfileWidget::closeDataset()
{
    if ( m_cachedDataset ) {
        GDALClose( m_cachedDataset );
        m_cachedDataset = nullptr;
        m_cachedSource.clear();
    }
}

// ── Public methods ───────────────────────────────────────────────────────────

void SpectralProfileWidget::setProfile( const QgsPointXY &point, QgsRasterLayer *layer )
{
    // Supersede whatever sample is still in flight BEFORE deciding how this
    // request is served: the local path lands synchronously, so without this
    // bump a network sample from an earlier click would repaint over the
    // result this call just produced (#1561).
    ++m_samplingGeneration;

    m_point = point;
    m_rasterLayer = layer;
    m_rasterLayerId = layer ? layer->id() : QString();

    if ( layer && isNetworkSource( layer->source() ) )
    {
        // A network-backed source (a /vsicurl/ COG fetched through STAC, say)
        // can cost a network round trip per GDAL call: sampling it here would
        // freeze the identify slot that called us (#1561). The worker opens
        // its own handle; the chart repaints when the sample lands.
        SICNU_LOG_INFO( SicnuLogTags::Widgets, QString( "Extracting spectral profile off the GUI thread: layer=%1, point=(%2, %3)" )
            .arg( layer->name() ).arg( point.x(), 0, 'f', 4 ).arg( point.y(), 0, 'f', 4 ) );
        startRemoteSampling( layer->source(), point, layer );
        return;
    }

    extractProfile( point, layer );
    update();
}

void SpectralProfileWidget::startRemoteSampling( const QString &source, const QgsPointXY &point,
                                                 QgsRasterLayer *layer )
{
    // The project→layer CRS transform is pure computation and stays here; the
    // worker only reads pixels. The generation was already bumped by the
    // caller (setProfile), which supersedes any sample still in flight;
    // bumping once more keeps the invariant local to this seam. Every entry
    // point that replaces the chart state (setProfile, setSpectrum, clear,
    // layer removal) bumps it, so a stale landing can never overwrite a newer
    // request's result.
    const std::optional<QgsPointXY> layerPoint = toLayerCrs( point, layer );
    if ( !layerPoint )
    {
        resetProfileState();
        m_layerName = layer->name();
        m_errorMessage = tr( "Cannot transform the clicked point into the layer CRS — no profile extracted" );
        update();
        return;
    }
    m_errorMessage.clear();
    const QString layerName = layer->name();
    const quint64 generation = ++m_samplingGeneration;
    const QPointer<SpectralProfileWidget> self( this );

    resetProfileState();
    m_layerName = layerName;

    m_sampler.setFuture( QtConcurrent::run( &samplingPool(),
        [self, generation, source, layerPoint]() -> ProfileSample {
            ProfileSample sample;
            if ( !self )
                return sample; // widget died mid-flight: nothing to land on
            sample = sampleProfileGdal( source, *layerPoint );
            sample.generation = generation;
            return sample;
        } ) );
    update();
}

void SpectralProfileWidget::landSample( const ProfileSample &sample )
{
    resetProfileState();
    if ( !sample.ok )
    {
        update();
        return;
    }

    m_values = sample.values;
    m_bandLabels = sample.bandLabels;
    m_wavelengths = sample.wavelengths;
    m_fwhm = sample.fwhm;
    for ( int i = 0; i < m_bandLabels.size(); ++i )
    {
        if ( m_bandLabels[i].isEmpty() )
            m_bandLabels[i] = QObject::tr( "Band %1" ).arg( i + 1 );
    }
    // Same range accounting as the inline path: failed band reads and other
    // non-finite values never move the range.
    for ( double v : m_values )
    {
        if ( !std::isfinite( v ) ) continue;
        if ( v < m_minValue ) m_minValue = v;
        if ( v > m_maxValue ) m_maxValue = v;
    }

    finalizeProfile();
    update();
}

void SpectralProfileWidget::setSpectrum( const QVector<double> &values,
                                         const QVector<double> &wavelengths,
                                         const QVector<QString> &labels,
                                         const QString &layerName )
{
    // Same supersede rule as setProfile(): an ROI mean spectrum (or any other
    // precomputed spectrum) lands here on the GUI thread, and a network sample
    // still in flight from an earlier click must not repaint over it (#1561).
    ++m_samplingGeneration;

    // Display a precomputed spectrum (e.g. an ROI mean spectrum from the
    // SpectralRoiProfile kernel) in the same chart as a point profile.
    m_values = values;
    m_wavelengths = wavelengths.size() == values.size() ? wavelengths : QVector<double>();
    m_bandLabels = labels.size() == values.size() ? labels : QVector<QString>();
    m_fwhm.fill( 0.0, values.size() ); // ROI spectra carry no FWHM source
    m_layerName = layerName;

    // The chart's Y range derives from the displayed values (extractProfile
    // is not involved for precomputed spectra); reset on the raw range. A
    // spectrum with no finite samples is empty data, not a plottable profile.
    m_minValue = 0.0;
    m_maxValue = 0.0;
    bool anyValid = false;
    for ( double v : values )
    {
        if ( !std::isfinite( v ) )
            continue;
        anyValid = true;
        m_minValue = (std::min)( m_minValue, v );
        m_maxValue = (std::max)( m_maxValue, v );
    }
    m_hasData = anyValid;
    if ( m_minValue >= m_maxValue )
        m_maxValue = m_minValue + 1.0;

    m_displayDirty = true;
    update();
}

void SpectralProfileWidget::setContinuumRemovalEnabled( bool enabled )
{
    if ( m_continuumRemoval == enabled )
        return;
    m_continuumRemoval = enabled;
    m_displayDirty = true;
    update();
}

void SpectralProfileWidget::plotRange( double *vMin, double *vMax ) const
{
    if ( m_continuumRemoval )
    {
        // Materialize the memoized transform first: when continuum removal
        // cannot run (typically fewer than three finite bands), displayValues
        // falls back to RAW values and the axes must use the raw range too.
        if ( m_displayDirty )
            (void)displayValues();
        if ( !m_continuumRemovalFailed )
        {
            *vMin = 0.0;
            *vMax = 1.0;
            return;
        }
    }
    *vMin = m_minValue;
    *vMax = m_maxValue;
}

QVector<double> SpectralProfileWidget::displayValues() const
{
    if ( !m_continuumRemoval )
        return m_values;
    if ( !m_displayDirty )
        return m_displayCache;
    if ( m_values.isEmpty() )
        return m_values;

    // Continuum removal kernel: reflectance / convex-hull continuum per band,
    // in (0, 1]. NaN bands are mapped to the nodata sentinel for the kernel.
    std::vector<float> raw;
    raw.reserve( m_values.size() );
    for ( double v : m_values )
        raw.push_back( std::isnan( v ) ? SpectralClassification::kNoDataSentinel
                                : static_cast<float>( v ) );
    std::vector<float> cr( raw.size() );
    if ( !SpectralClassification::continuumRemoval( raw.data(), cr.data(),
                                                    static_cast<int>( raw.size() ),
                                                    SpectralClassification::kNoDataSentinel ) )
    {
        // Failed transforms display RAW data, so remember that fact together
        // with the memoized result: plotRange() must not keep advertising the
        // CR-only [0, 1] interval while raw physical values are on screen.
        m_displayCache = m_values;
        m_continuumRemovalFailed = true;
        m_displayDirty = false;
        return m_displayCache;
    }

    m_displayCache.clear();
    m_displayCache.reserve( cr.size() );
    for ( float v : cr )
        m_displayCache.append( std::isnan( v ) ? std::numeric_limits<double>::quiet_NaN()
                                               : static_cast<double>( v ) );
    m_continuumRemovalFailed = false;
    m_displayDirty = false;
    return m_displayCache;
}

void SpectralProfileWidget::clear()
{
    // A cleared chart must not be repainted by a sample that is still in
    // flight: bumping the generation makes its landing a no-op (#1561).
    ++m_samplingGeneration;
    m_values.clear();
    m_bandLabels.clear();
    m_wavelengths.clear();
    m_fwhm.clear();
    m_layerName.clear();
    m_hasData = false;
    m_rasterLayer = nullptr;
    m_minValue = 0.0;
    m_maxValue = 0.0;
    m_displayDirty = true;
    m_displayCache.clear();
    update();
}

// ── GDAL extraction ──────────────────────────────────────────────────────────

double SpectralProfileWidget::xFractionForBand( int i, int bandCount ) const
{
    if ( bandCount > 1 && m_wavelengths.size() == static_cast<int>( bandCount ) )
    {
        double minWl = m_wavelengths[0];
        double maxWl = m_wavelengths[0];
        bool allValid = true;
        for ( double w : m_wavelengths )
        {
            if ( w <= 0.0 || !std::isfinite( w ) )
            {
                allValid = false;
                break;
            }
            minWl = (std::min)( minWl, w );
            maxWl = (std::max)( maxWl, w );
        }
        if ( allValid && maxWl > minWl )
            return ( m_wavelengths[i] - minWl ) / ( maxWl - minWl );
    }
    return bandCount > 1
        ? static_cast<double>( i ) / ( bandCount - 1 )
        : 0.5;
}

void SpectralProfileWidget::resetProfileState()
{
    m_values.clear();
    m_bandLabels.clear();
    m_wavelengths.clear();
    m_fwhm.clear();
    m_errorMessage.clear();
    m_hasData = false;
    m_minValue = (std::numeric_limits<double>::max)();
    m_maxValue = std::numeric_limits<double>::lowest();
}

void SpectralProfileWidget::finalizeProfile()
{
    bool anyValid = false;
    for ( int i = 0; i < m_values.size(); ++i )
    {
        if ( !std::isnan( m_values[i] ) ) { anyValid = true; break; }
    }

    m_hasData = anyValid;
    if ( m_minValue >= m_maxValue )
        m_maxValue = m_minValue + 1.0;
    m_displayDirty = true;

    SICNU_LOG_DEBUG( SicnuLogTags::Widgets, QString( "Spectral profile extracted: %1 bands, hasData=%2" )
        .arg( m_values.size() ).arg( anyValid ) );
}

std::optional<QgsPointXY> SpectralProfileWidget::toLayerCrs( const QgsPointXY &point, QgsRasterLayer *layer ) const
{
    if ( !layer )
        return point;
    const QgsCoordinateReferenceSystem srcCrs = QgsProject::instance() ? QgsProject::instance()->crs() : QgsCoordinateReferenceSystem();
    const QgsCoordinateReferenceSystem dstCrs = layer->crs();
    if ( srcCrs.isValid() && dstCrs.isValid() && srcCrs != dstCrs )
    {
      try
      {
        QgsCoordinateTransform ct( srcCrs, dstCrs, QgsProject::instance() );
        return ct.transform( point );
      }
      catch ( ... )
      {
        // X-IO-02-F03: a failed transform must NOT degrade to the raw map
        // coordinate — that point is in the wrong CRS and samples wrong
        // pixels, with the range check powerless to catch every projection
        // combination. Refuse; the caller surfaces the failure.
        return std::nullopt;
      }
    }
    return point;
}

void SpectralProfileWidget::extractProfile( const QgsPointXY &point, QgsRasterLayer *layer )
{
    resetProfileState();

    if ( !layer )
        return;

    SICNU_LOG_INFO( SicnuLogTags::Widgets, QString( "Extracting spectral profile: layer=%1, point=(%2, %3)" )
        .arg( layer->name() ).arg( point.x(), 0, 'f', 4 ).arg( point.y(), 0, 'f', 4 ) );

    m_layerName = layer->name();

    // Use cached dataset if the source hasn't changed
    const QString source = layer->source();
    if ( !m_cachedDataset || m_cachedSource != source ) {
        closeDataset();
        m_cachedDataset = GDALOpen( source.toUtf8().constData(), GA_ReadOnly );
        m_cachedSource = source;
    }

    GDALDatasetH dataset = m_cachedDataset;
    if ( !dataset )
        return;

    const int bandCount = GDALGetRasterCount( dataset );
    if ( bandCount < 1 )
        return;

    // Convert map coordinate (project/map CRS) to layer CRS, then to pixel.
    double adfGeoTransform[6];
    if ( GDALGetGeoTransform( dataset, adfGeoTransform ) != CE_None )
        return;

    const std::optional<QgsPointXY> layerPt = toLayerCrs( point, layer );
    if ( !layerPt )
    {
        resetProfileState();
        m_errorMessage = tr( "Cannot transform the clicked point into the layer CRS — no profile extracted" );
        update();
        return;
    }
    m_errorMessage.clear();
    const QgsPointXY srcPt = *layerPt;
    double x = srcPt.x();
    double y = srcPt.y();
    if ( std::abs( adfGeoTransform[1] ) < 1e-12 || std::abs( adfGeoTransform[5] ) < 1e-12 )
        return;
    double col = ( x - adfGeoTransform[0] ) / adfGeoTransform[1];
    double row = ( y - adfGeoTransform[3] ) / adfGeoTransform[5];

    // Check bounds
    const int nXSize = GDALGetRasterXSize( dataset );
    const int nYSize = GDALGetRasterYSize( dataset );
    if ( col < 0 || col >= nXSize || row < 0 || row >= nYSize )
        return;

    const int pixelX = static_cast<int>( col );
    const int pixelY = static_cast<int>( row );

    m_values.resize( bandCount );
    m_bandLabels.resize( bandCount );
    m_wavelengths.resize( bandCount );
    m_fwhm.resize( bandCount );

    for ( int i = 0; i < bandCount; ++i )
    {
        GDALRasterBandH band = GDALGetRasterBand( dataset, i + 1 );

        // NoData sentinel must not enter the plotted values: a masked
        // pixel would otherwise draw as a real -9999/0 sample and
        // flatten the Y axis to the sentinel range.
        int hasNoData = 0;
        const double noDataVal = GDALGetRasterNoDataValue( band, &hasNoData );

        double pixelValue = 0.0;
        CPLErr err = GDALRasterIO( band, GF_Read,
                                   pixelX, pixelY, 1, 1,
                                   &pixelValue, 1, 1,
                                   GDT_Float64, 0, 0 );

        if ( err == CE_None )
        {
            m_values[i] = pixelValue;
            const bool isNoData = hasNoData && std::isfinite( noDataVal )
                                  && isNoDataPixel( pixelValue, noDataVal );
            if ( isNoData || !std::isfinite( pixelValue ) )
                m_values[i] = std::numeric_limits<double>::quiet_NaN();
            else
            {
                if ( pixelValue < m_minValue ) m_minValue = pixelValue;
                if ( pixelValue > m_maxValue ) m_maxValue = pixelValue;
            }
        }
        else
        {
            m_values[i] = std::numeric_limits<double>::quiet_NaN();
        }

        const char *desc = GDALGetDescription( band );
        if ( desc && desc[0] != '\0' )
            m_bandLabels[i] = QString::fromUtf8( desc );
        else
            m_bandLabels[i] = QObject::tr( "Band %1" ).arg( i + 1 );

        // Wavelength-aware X axis: read the band's WAVELENGTH metadata (nm)
        // written by product stacking (ADR 0065); 0 when absent.
        const char *wl = GDALGetMetadataItem( band, "WAVELENGTH", nullptr );
        bool wlOk = false;
        const double wlValue = wl ? QString::fromUtf8( wl ).toDouble( &wlOk ) : 0.0;
        m_wavelengths[i] = ( wlOk && wlValue > 0.0 ) ? wlValue : 0.0;

        // FWHM metadata (nm), 0 when absent (D1 surface for library matching).
        const char *fwhm = GDALGetMetadataItem( band, "FWHM", nullptr );
        bool fwhmOk = false;
        const double fwhmValue = fwhm ? QString::fromUtf8( fwhm ).toDouble( &fwhmOk ) : 0.0;
        m_fwhm[i] = ( fwhmOk && fwhmValue > 0.0 ) ? fwhmValue : 0.0;
    }

    finalizeProfile();
}

// ── Painting ─────────────────────────────────────────────────────────────────

void SpectralProfileWidget::paintEvent( QPaintEvent *event )
{
    Q_UNUSED( event );

    QPainter painter( this );
    painter.setRenderHint( QPainter::Antialiasing, true );
    painter.fillRect( rect(), palette().color( QPalette::Window ) );

    const int margin = 50;
    const int bottomMargin = 50;

    QRect chartRect( margin, 30, width() - margin - 20, height() - 30 - bottomMargin );

    if ( !m_hasData )
    {
        painter.setPen( palette().color( QPalette::PlaceholderText ) );
        painter.setFont( QFont( "sans-serif", 11 ) );
        painter.drawText( rect(), Qt::AlignCenter,
                          !m_errorMessage.isEmpty()
                              ? m_errorMessage
                              : m_rasterLayer
                                    ? tr( "No valid pixel data at this location" )
                                    : tr( "Click on a raster layer to view spectral profile" ) );
        return;
    }

    // Title
    painter.setPen( palette().color( QPalette::Text ) );
    painter.setFont( QFont( "sans-serif", 10, QFont::Bold ) );
    QString title = tr( "Spectral Profile — %1" ).arg( m_layerName );
    painter.drawText( QRect( margin, 0, width() - margin - 20, 18 ),
                      Qt::AlignLeft | Qt::AlignVCenter, title );

    // Subtitle with coordinates
    painter.setPen( palette().color( QPalette::PlaceholderText ) );
    painter.setFont( QFont( "sans-serif", 8 ) );
    QString subtitle = tr( "Point: (%1, %2)" )
                           .arg( m_point.x(), 0, 'f', 4 )
                           .arg( m_point.y(), 0, 'f', 4 );
    painter.drawText( QRect( margin, 16, width() - margin - 20, 14 ),
                      Qt::AlignLeft | Qt::AlignVCenter, subtitle );

    drawChart( painter, chartRect );
}

void SpectralProfileWidget::drawChart( QPainter &painter, const QRect &chartRect )
{
    // Background
    painter.fillRect( chartRect, palette().color( QPalette::Base ) );
    painter.setPen( QPen( palette().color( QPalette::Mid ), 1 ) );
    painter.drawRect( chartRect.adjusted( 0, 0, -1, -1 ) );

    // Horizontal grid lines
    painter.setPen( QPen( gridLineColor( palette() ), 1, Qt::DashLine ) );
    const int gridLines = 4;
    for ( int i = 1; i <= gridLines; ++i )
    {
        int y = chartRect.top() + chartRect.height() * i / ( gridLines + 1 );
        painter.drawLine( chartRect.left(), y, chartRect.right(), y );
    }

    drawLine( painter, chartRect );
    drawAxes( painter, chartRect );
}

void SpectralProfileWidget::drawLine( QPainter &painter, const QRect &chartRect )
{
    const QVector<double> values = displayValues();
    const int bandCount = values.size();
    if ( bandCount < 1 )
        return;

    // Continuum-removed values lie in (0, 1]; raw values use the extracted
    // data range. Both drawLine and drawAxes must agree (plotRange).
    double vMin = 0.0, vMax = 1.0;
    plotRange( &vMin, &vMax );
    const double valueRange = vMax - vMin;
    if ( valueRange <= 0.0 )
        return;

    // Per-band X fractions (wavelength-scaled when metadata is present) are
    // computed once and reused by the marker loop, the value-label loop, and
    // the axis labels so annotations stay aligned with their markers.
    QVector<double> xFracs( bandCount );
    for ( int i = 0; i < bandCount; ++i )
        xFracs[i] = xFractionForBand( i, bandCount );

    // Calculate point positions. Bands whose read failed carry NaN (and inf
    // is not drawable either): they get no point and the polyline breaks
    // across the gap (a NaN cast to int is undefined behavior and would paint
    // a garbage segment).
    QVector<QPoint> points;
    QVector<int> pointBands;
    points.reserve( bandCount );
    pointBands.reserve( bandCount );

    for ( int i = 0; i < bandCount; ++i )
    {
        if ( !std::isfinite( values[i] ) )
            continue;
        double yFrac = ( values[i] - vMin ) / valueRange;

        int px = chartRect.left() + static_cast<int>( xFracs[i] * chartRect.width() );
        int py = chartRect.bottom() - static_cast<int>( yFrac * chartRect.height() );

        points.append( QPoint( px, py ) );
        pointBands.append( i );
    }

    if ( points.isEmpty() )
        return;

    // Draw the connecting line. Only neighboring original bands are joined:
    // collapsing across a missing band would hide the NaN/read-failure gap.
    if ( points.size() > 1 )
    {
        QPen linePen( QColor( 66, 133, 244 ), 2, Qt::SolidLine );
        painter.setPen( linePen );
        for ( int i = 0; i < points.size() - 1; ++i )
        {
            if ( pointBands[i + 1] == pointBands[i] + 1 )
                painter.drawLine( points[i], points[i + 1] );
        }
    }

    // Draw point markers and value labels (NaN bands have no point)
    painter.setFont( QFont( "sans-serif", 7 ) );
    for ( int i = 0; i < points.size(); ++i )
    {
        // Marker
        painter.setPen( QPen( QColor( 50, 110, 210 ), 1 ) );
        painter.setBrush( QColor( 66, 133, 244 ) );
        painter.drawEllipse( points[i], 4, 4 );
    }
    for ( int i = 0; i < bandCount; ++i )
    {
        // Value label above the point, aligned with the marker (same X
        // fraction and same Y mapping as the point loop).
        if ( std::isfinite( values[i] ) )
        {
            const int px = chartRect.left() + static_cast<int>( xFracs[i] * chartRect.width() );
            const int py = chartRect.bottom() - static_cast<int>(
                ( ( values[i] - vMin ) / valueRange ) * chartRect.height() );
            painter.setPen( palette().color( QPalette::Text ) );
            const QString valText = formatValue( values[i] );
            QFontMetrics fm( painter.font() );
            int tw = fm.horizontalAdvance( valText );
            int labelY = py - 8;
            if ( labelY < chartRect.top() + 4 )
                labelY = py + 14;
            painter.drawText( px - tw / 2, labelY, valText );
        }
    }
}

void SpectralProfileWidget::drawAxes( QPainter &painter, const QRect &chartRect )
{
    painter.setPen( palette().color( QPalette::Text ) );
    painter.setFont( QFont( "sans-serif", 8 ) );
    const QFontMetrics fm( painter.font() );

    const int bandCount = m_bandLabels.size();

    // X axis: band labels (rotated if many bands)
    if ( bandCount > 0 )
    {
        const int xLabelY = chartRect.bottom() + 4;

        // Decide whether to show all labels or a subset
        bool showAll = bandCount <= 8;
        int step = showAll ? 1 : (std::max)( 1, bandCount / 8 );

        for ( int i = 0; i < bandCount; i += step )
        {
            double xFrac = xFractionForBand( i, bandCount );
            int x = chartRect.left() + static_cast<int>( xFrac * chartRect.width() );

            QString label = m_bandLabels[i];
            // Truncate long labels
            if ( label.size() > 10 )
                label = label.left( 9 ) + QStringLiteral( "..." );

            int labelW = fm.horizontalAdvance( label );

            painter.save();
            if ( bandCount > 6 )
            {
                // Rotate labels for readability
                painter.translate( x, xLabelY + 4 );
                painter.rotate( 45 );
                painter.drawText( 0, 0, label );
            }
            else
            {
                painter.drawText( x - labelW / 2, xLabelY + fm.ascent(), label );
            }
            painter.restore();
        }

        // X axis title: wavelength-scaled when the bands carry WAVELENGTH
        // metadata, else band-indexed.
        painter.setFont( QFont( "sans-serif", 9 ) );
        const QFontMetrics fmTitle( painter.font() );
        const bool wavelengthAxis = ( m_wavelengths.size() == static_cast<int>( bandCount ) )
                                    && std::none_of( m_wavelengths.begin(), m_wavelengths.end(),
                                                     []( double w ) { return w <= 0.0; } );
        QString xTitle = wavelengthAxis ? tr( "Wavelength (nm)" ) : tr( "Band" );
        int xTitleX = chartRect.left() + ( chartRect.width() - fmTitle.horizontalAdvance( xTitle ) ) / 2;
        int xTitleY = chartRect.bottom() + 4 + ( bandCount > 6 ? 40 : fm.height() + 4 );
        painter.drawText( xTitleX, xTitleY, xTitle );
    }

    // Y axis: value labels. The range must match drawLine's plotRange so the
    // axis describes the curve actually plotted (raw range or CR [0, 1]).
    double vMin = 0.0, vMax = 1.0;
    plotRange( &vMin, &vMax );
    if ( vMax > vMin )
    {
        // Top (max)
        QString topLabel = formatValue( vMax );
        painter.drawText( chartRect.left() - fm.horizontalAdvance( topLabel ) - 6,
                          chartRect.top() + fm.ascent(), topLabel );

        // Bottom (min)
        QString botLabel = formatValue( vMin );
        painter.drawText( chartRect.left() - fm.horizontalAdvance( botLabel ) - 6,
                          chartRect.bottom() + fm.ascent(), botLabel );

        // Mid value
        double midValue = ( vMin + vMax ) / 2.0;
        int midY = chartRect.top() + chartRect.height() / 2;
        QString midLabel = formatValue( midValue );
        painter.drawText( chartRect.left() - fm.horizontalAdvance( midLabel ) - 6,
                          midY + fm.ascent() / 2, midLabel );
    }

    // Y axis title (rotated)
    painter.save();
    painter.setFont( QFont( "sans-serif", 9 ) );
    const QFontMetrics fmTitle( painter.font() );
    QString yTitle = m_continuumRemoval ? tr( "Continuum Removed" ) : tr( "Pixel Value" );
    int yTitleX = 10;
    int yTitleY = chartRect.top() + ( chartRect.height() + fmTitle.horizontalAdvance( yTitle ) ) / 2;
    painter.translate( yTitleX, yTitleY );
    painter.rotate( -90 );
    painter.drawText( 0, 0, yTitle );
    painter.restore();
}

// ─── D13 · exp_gui spectral workbench seam ─────────────────────────────────

namespace exp_gui
{
  namespace
  {
    const QMargins kChartMargins{ 56, 18, 18, 34 };

    /// Worker-side band sampling: opens its OWN GDAL handle (GDAL datasets
    /// must never be shared across threads) and reads one pixel across all
    /// bands plus the WAVELENGTH metadata (nm) per band. Free function — no
    /// QObject participation on the worker thread.
    QVector<double> sampleBandsGdal( const QString &sourcePath, const QgsPointXY &point,
                                     int bandCount, QVector<double> *wavelengths )
    {
      QVector<double> values;
      wavelengths->clear();
      if ( bandCount <= 0 )
        return values;
      values.resize( bandCount );
      wavelengths->resize( bandCount );

      GDALDatasetH dataset = GDALOpenEx( sourcePath.toUtf8().constData(),
                                         GDAL_OF_RASTER | GDAL_OF_READONLY, nullptr, nullptr, nullptr );
      if ( !dataset )
        return QVector<double>();

      double geotransform[6] = { 0, 1, 0, 0, 0, 1 };
      GDALGetGeoTransform( dataset, geotransform );
      // North-up affine inverse (world file convention, gt[2] = gt[4] = 0).
      const double col = ( point.x() - geotransform[0] ) / geotransform[1];
      const double row = ( point.y() - geotransform[3] ) / geotransform[5];
      const bool inRaster = col >= 0 && row >= 0 && col < GDALGetRasterXSize( dataset ) &&
                            row < GDALGetRasterYSize( dataset );

      for ( int b = 1; b <= bandCount; ++b )
      {
        GDALRasterBandH band = GDALGetRasterBand( dataset, b );
        double pixel[1] = { 0.0 };
        double value = std::numeric_limits<double>::quiet_NaN();
        int hasNoData = false;
        if ( inRaster &&
             GDALRasterIO( band, GF_Read, static_cast<int>( col ), static_cast<int>( row ), 1, 1,
                           pixel, 1, 1, GDT_Float64, 0, 0 ) == CE_None )
        {
          const double sentinel = GDALGetRasterNoDataValue( band, &hasNoData );
          const bool masked = hasNoData && pixel[0] == sentinel;
          if ( !masked && std::isfinite( pixel[0] ) )
            value = pixel[0];
        }
        values[b - 1] = value;

        const char *wl = GDALGetMetadataItem( band, "WAVELENGTH", nullptr );
        bool ok = false;
        const double wlValue = wl ? QString::fromUtf8( wl ).toDouble( &ok ) : 0.0;
        ( *wavelengths )[b - 1] = ( ok && wlValue > 0.0 ) ? wlValue : 0.0;
      }
      GDALClose( dataset );
      return values;
    }
  } // namespace

  SpectralProfileWidget::SpectralProfileWidget( QWidget *parent )
    : QWidget( parent )
  {
    setMouseTracking( true ); // crosshair tracking without button press
    setMinimumSize( 320, 220 );
    connect( &m_sampler, &QFutureWatcher<ProfileSample>::finished, this, [this] {
      m_sampling = false;
      if ( m_sampler.isCanceled() )
      {
        update();
        return;
      }
      // finished() implies the future is done: the result is available.
      const ProfileSample sample = m_sampler.result();
      const bool current = sample.generation == m_requestGeneration;
      if ( current && sample.ok )
      {
        setSpectrum( sample.values, sample.wavelengths, {}, sample.layerName, true );
        emit profileReady();
      }
      // Latest-click-wins: a click queued while the worker was busy starts
      // now. Superseded samples are dropped instead of being allowed to
      // repaint over the newer request.
      if ( m_hasPendingSample && m_pendingLayer )
      {
        const QgsPointXY pendingPoint = m_pendingPoint;
        QgsRasterLayer *pendingLayer = m_pendingLayer;
        m_hasPendingSample = false;
        m_pendingLayer.clear();
        setProfile( pendingPoint, pendingLayer );
        return;
      }
      m_hasPendingSample = false;
      m_pendingLayer.clear();
      update();
    } );
  }

  SpectralProfileWidget::~SpectralProfileWidget() = default;

  void SpectralProfileWidget::setProfile( const QgsPointXY &point, QgsRasterLayer *layer )
  {
    if ( !layer || !layer->isValid() )
    {
      clear();
      return;
    }
    if ( m_observedLayer != layer )
    {
      // Lifecycle guard: when the layer dies (user removed it from the
      // project) the widget resets itself instead of touching a dead layer.
      if ( m_layerDestroyedConnection )
        disconnect( m_layerDestroyedConnection );
      m_layerDestroyedConnection =
        connect( layer, &QObject::destroyed, this, [this]( QObject * ) {
          m_observedLayer.clear();
          m_sampler.cancel();
          clear();
        } );
      m_observedLayer = layer;
    }
    m_point = point;
    m_layerName = layer->name();

    if ( m_sampling )
    {
      // Queue only the newest request. Every click invalidates the worker
      // sample that is currently in flight, so an obsolete landing cannot
      // overwrite the state for the click the user most recently made.
      m_pendingPoint = point;
      m_pendingLayer = layer;
      m_hasPendingSample = true;
      ++m_requestGeneration;
      return;
    }

    clear();
    emit inspectionPointChanged( point );

    m_sampling = true;
    const quint64 generation = ++m_requestGeneration;
    const QString sourcePath = layer->source();
    const int bandCount = layer->bandCount();
    const QString layerName = m_layerName;
    const QPointer<SpectralProfileWidget> self( this );
    // Bounded scan pool, never QThreadPool::globalInstance(): one scene-wide
    // GDAL scan used to saturate every global worker and starve canvas
    // rendering (#797).
    m_sampler.setFuture( QtConcurrent::run( &samplingPool(), [self, generation, sourcePath, point, bandCount, layerName]() -> ProfileSample {
      ProfileSample sample;
      if ( !self )
        return sample; // widget died mid-flight: nothing to land on
      sample.values = sampleBandsGdal( sourcePath, point, bandCount, &sample.wavelengths );
      sample.ok = !sample.values.isEmpty();
      sample.layerName = layerName;
      sample.generation = generation;
      return sample;
    } ) );
  }

  void SpectralProfileWidget::setSpectrum( const QVector<double> &values,
                                           const QVector<double> &wavelengths,
                                           const QVector<QString> &labels, const QString &layerName,
                                           bool preservePendingSample )
  {
    if ( values.isEmpty() )
    {
      clear();
      return;
    }
    // A synchronous replacement supersedes any sample still in flight. The
    // worker's own landing uses preservePendingSample so it cannot eat the
    // newest click queued while that worker was running.
    ++m_requestGeneration;
    if ( !preservePendingSample )
    {
      m_hasPendingSample = false;
      m_pendingLayer.clear();
    }
    m_values = values;
    m_wavelengths = wavelengths;
    m_wavelengths.resize( m_values.size() );
    m_labels = labels;
    m_layerName = layerName;
    m_hasData = false;
    m_minValue = std::numeric_limits<double>::infinity();
    m_maxValue = -std::numeric_limits<double>::infinity();
    for ( double v : m_values )
    {
      if ( std::isnan( v ) )
        continue;
      m_hasData = true;
      m_minValue = std::min( m_minValue, v );
      m_maxValue = std::max( m_maxValue, v );
    }
    if ( m_minValue >= m_maxValue )
      m_maxValue = m_minValue + 1.0;
    m_hoverIndex = -1;
    update();
  }

  void SpectralProfileWidget::clear()
  {
    ++m_requestGeneration;
    m_hasPendingSample = false;
    m_pendingLayer.clear();
    m_values.clear();
    m_wavelengths.clear();
    m_labels.clear();
    m_hasData = false;
    m_minValue = m_maxValue = 0.0;
    m_hoverIndex = -1;
    update();
  }

  void SpectralProfileWidget::paintEvent( QPaintEvent * )
  {
    QPainter painter( this );
    painter.setRenderHint( QPainter::Antialiasing, true );

    const QRect chart = rect().marginsRemoved( kChartMargins );
    painter.fillRect( chart, QColor( 25, 28, 34 ) );
    painter.setPen( QColor( 90, 98, 110 ) );
    painter.drawRect( chart );

    if ( !m_hasData )
    {
      painter.setPen( QColor( 128, 136, 148 ) );
      painter.drawText( rect(), Qt::AlignCenter, tr( "Click the map to inspect a spectral profile" ) );
      return;
    }

    // Wavelength-scaled X axis when every band carries WAVELENGTH metadata,
    // otherwise a plain band-index axis (same rule as the legacy widget).
    const int n = m_values.size();
    bool useWavelengths = m_wavelengths.size() == n;
    for ( int i = 0; useWavelengths && i < n; ++i )
      useWavelengths = m_wavelengths[i] > 0.0;
    double wlMin = 0.0;
    double wlMax = static_cast<double>( n - 1 );
    if ( useWavelengths )
    {
      const auto range = std::minmax_element( m_wavelengths.begin(), m_wavelengths.end() );
      wlMin = *range.first;
      wlMax = *range.second;
    }

    auto xPos = [&]( int i ) -> double {
      const double t = useWavelengths && wlMax > wlMin
                         ? ( m_wavelengths[i] - wlMin ) / ( wlMax - wlMin )
                         : ( n > 1 ? static_cast<double>( i ) / ( n - 1 ) : 0.0 );
      return chart.left() + t * chart.width();
    };
    auto yPos = [&]( double v ) -> double {
      return chart.bottom() - ( v - m_minValue ) / ( m_maxValue - m_minValue ) * chart.height();
    };

    painter.setPen( palette().color( QPalette::Text ) );
    painter.drawText( QRect( chart.left(), chart.bottom() + 4, chart.width(), 16 ),
                      Qt::AlignHCenter,
                      useWavelengths ? tr( "wavelength (nm)" ) : tr( "band" ) );
    painter.drawText( QRect( chart.left(), chart.bottom() + 4, 60, 16 ), Qt::AlignLeft,
                      QString::number( useWavelengths ? wlMin : 0.0, 'f', 0 ) );
    painter.drawText( QRect( chart.right() - 60, chart.bottom() + 4, 60, 16 ), Qt::AlignRight,
                      QString::number( useWavelengths ? wlMax : n - 1.0, 'f', 0 ) );

    QPolygonF line;
    line.reserve( n );
    for ( int i = 0; i < n; ++i )
    {
      if ( std::isnan( m_values[i] ) )
        continue;
      line << QPointF( xPos( i ), yPos( m_values[i] ) );
    }
    QPen pen( QColor( 92, 200, 245 ), 1.6 );
    painter.setPen( pen );
    painter.drawPolyline( line );

    // Crosshair at the hover sample.
    if ( m_hoverIndex >= 0 && m_hoverIndex < n && !std::isnan( m_values[m_hoverIndex] ) )
    {
      const QPointF p( xPos( m_hoverIndex ), yPos( m_values[m_hoverIndex] ) );
      QPen cross( QColor( 250, 200, 90 ), 1.0, Qt::DashLine );
      painter.setPen( cross );
      painter.drawLine( QPointF( p.x(), chart.top() ), QPointF( p.x(), chart.bottom() ) );
      painter.drawEllipse( p, 3.0, 3.0 );
    }
  }

  void SpectralProfileWidget::mouseMoveEvent( QMouseEvent *event )
  {
    if ( !m_hasData || m_values.isEmpty() )
    {
      event->ignore();
      return;
    }
    const QRect chart = rect().marginsRemoved( kChartMargins );
    const int n = m_values.size();
    bool useWavelengths = m_wavelengths.size() == n;
    for ( int i = 0; useWavelengths && i < n; ++i )
      useWavelengths = m_wavelengths[i] > 0.0;
    double wlMin = 0.0;
    double wlMax = static_cast<double>( n - 1 );
    if ( useWavelengths )
    {
      const auto range = std::minmax_element( m_wavelengths.begin(), m_wavelengths.end() );
      wlMin = *range.first;
      wlMax = *range.second;
    }

    int best = -1;
    double bestDistance = std::numeric_limits<double>::infinity();
    for ( int i = 0; i < n; ++i )
    {
      if ( std::isnan( m_values[i] ) )
        continue;
      const double w = useWavelengths ? m_wavelengths[i] : static_cast<double>( i );
      const double t = wlMax > wlMin ? ( w - wlMin ) / ( wlMax - wlMin ) : 0.0;
      const double distance = std::abs( chart.left() + t * chart.width() - event->position().x() );
      if ( distance < bestDistance )
      {
        bestDistance = distance;
        best = i;
      }
    }
    if ( best != m_hoverIndex )
    {
      m_hoverIndex = best;
      update(); // O(1) work per frame — comfortably inside the 60 FPS budget
    }
    if ( best >= 0 )
    {
      // The crosshair is a continuous readout: report the spectrum at the
      // CURSOR (linear interpolation between the bracketing samples, clamped
      // into the chart), not the nearest band index — snapping would emit a
      // boundary sample whenever the cursor sits beside the chart midpoint.
      const double tCursor = chart.width() > 0
                               ? std::clamp( ( event->position().x() - chart.left() )
                                               / static_cast<double>( chart.width() ),
                                             0.0, 1.0 )
                               : 0.0;
      const double wavelength = useWavelengths
                                  ? wlMin + tCursor * ( wlMax - wlMin )
                                  : tCursor * static_cast<double>( n - 1 );
      double valueCursor = m_values[best];
      if ( n >= 2 )
      {
        int i0 = 0;
        int i1 = 0;
        double frac = 0.0;
        if ( useWavelengths && std::is_sorted( m_wavelengths.begin(), m_wavelengths.end() ) )
        {
          // Interpolate in PHYSICAL wavelength coordinates. Band indexes are
          // not a uniform wavelength grid when the source metadata is unevenly
          // spaced, so tCursor*(n-1) would bias the interpolated value.
          const auto upper = std::lower_bound( m_wavelengths.begin(), m_wavelengths.end(), wavelength );
          if ( upper == m_wavelengths.begin() )
          {
            i0 = i1 = 0;
          }
          else if ( upper == m_wavelengths.end() )
          {
            i0 = i1 = n - 1;
          }
          else
          {
            i1 = static_cast<int>( std::distance( m_wavelengths.begin(), upper ) );
            i0 = i1 - 1;
            const double span = m_wavelengths[i1] - m_wavelengths[i0];
            frac = span > 0.0 ? ( wavelength - m_wavelengths[i0] ) / span : 0.0;
          }
        }
        else
        {
          const double pos = tCursor * static_cast<double>( n - 1 );
          i0 = static_cast<int>( std::floor( pos ) );
          i1 = std::min( i0 + 1, n - 1 );
          frac = pos - static_cast<double>( i0 );
        }
        if ( i0 >= 0 && i1 < n && !std::isnan( m_values[i0] ) && !std::isnan( m_values[i1] ) )
          valueCursor = m_values[i0] + frac * ( m_values[i1] - m_values[i0] );
      }
      const double depth = m_maxValue > m_minValue
                             ? std::clamp( ( m_maxValue - valueCursor ) / ( m_maxValue - m_minValue ),
                                           0.0, 1.0 )
                             : 0.0;
      emit featureSelected( wavelength, depth );
    }
    event->accept();
  }
} // namespace exp_gui
