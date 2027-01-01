#include <filesystem>
#include "histogram_widget.h"
#include "core/sicnu_logging.h"

#include <raster/qgsrasterlayer.h>
#include <raster/qgsrasterdataprovider.h>
#include <qgsproject.h>

#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QBrush>
#include <QFont>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QCoreApplication>

#include "rs_scan_pool.h"

#include <gdal.h>
#include <gdal_priv.h>
#include <cpl_error.h>

#include <cmath>
#include <limits>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <unordered_map>

namespace
{
static std::atomic<uint64_t> s_globalRequestId{ 1 };
static std::mutex s_reqMutex;
static std::unordered_map<const HistogramWidget *, uint64_t> s_activeRequests;
} // namespace

HistogramWidget::HistogramWidget( QWidget *parent )
    : QWidget( parent )
{
    setMinimumSize( 340, 240 );
    setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );
    setMouseTracking( true );
    // #2308: without this, the widget's QSS background is never painted.
    setAttribute( Qt::WA_StyledBackground, true );

    connect( QgsProject::instance(), &QgsProject::layerRemoved,
             this, [this]( const QString &layerId ) {
                 if ( !m_rasterLayerId.isEmpty() && m_rasterLayerId == layerId ) {
                     m_rasterLayer = nullptr;
                     m_rasterLayerId.clear();
                     closeDataset();
                     update();
                 }
             } );
}

HistogramWidget::~HistogramWidget()
{
    closeDataset();
}

void HistogramWidget::closeDataset()
{
    {
        std::lock_guard<std::mutex> lock( s_reqMutex );
        s_activeRequests.erase( this );
    }
    m_scanError.clear();
    // #797: cancel the in-flight scan so the bounded pool stops reading GDAL
    // sources for a widget that is gone (results are dropped by the stale
    // check anyway; this ends the work itself).
    if ( m_scanGeneration )
        sicnu::app::RsScanPool::instance().cancel( m_scanGeneration, this );
    m_bandCache.clear();
    clearBandData();
}

void HistogramWidget::clearBandData()
{
    m_singleBandData = BandData();
    m_redData = BandData();
    m_greenData = BandData();
    m_blueData = BandData();
    // Cutoffs and piecewise points describe the old band's physical range; the
    // async scan re-anchors them from the new BandData when it lands.
    m_blackCutoff = 0.0;
    m_whiteCutoff = 255.0;
    m_gamma = 1.0;
    resetPiecewisePoints();
}

bool HistogramWidget::isActiveRequest( uint64_t reqId ) const
{
    std::lock_guard<std::mutex> lock( s_reqMutex );
    auto it = s_activeRequests.find( this );
    return it != s_activeRequests.end() && it->second == reqId;
}

void HistogramWidget::setRasterLayer( QgsRasterLayer *layer )
{
    if ( m_rasterLayer.data() == layer )
        return;
    m_rasterLayer = layer;
    m_rasterLayerId = layer ? layer->id() : QString();
    m_bandCache.clear();
    m_scanError.clear();
    // A newly bound layer must never inherit the previous layer's histogram
    // under its own title; the async scan repopulates BandData when it lands.
    clearBandData();
    setAccessibleName( QString() );
    if ( m_rasterLayer )
    {
        if ( m_rasterLayer->bandCount() >= 3 )
        {
            m_redBand = 1;
            m_greenBand = 2;
            m_blueBand = 3;
        }
        computeHistograms();
    }
    update();
}

void HistogramWidget::setBand( int bandNumber )
{
    // Out-of-range band numbers must not change m_band: the scan worker
    // silently skips unknown bands, which would leave the chart showing the
    // PREVIOUS band's data under the new band's title.
    if ( m_rasterLayer && ( bandNumber < 1 || bandNumber > m_rasterLayer->bandCount() ) )
    {
        m_scanError = tr( "Band %1 is outside 1..%2" ).arg( bandNumber ).arg( m_rasterLayer->bandCount() );
        setAccessibleName( m_scanError );
        update();
        return;
    }
    m_band = bandNumber;
    m_scanError.clear();
    if ( m_rasterLayer )
    {
        computeHistograms();
    }
    update();
}

void HistogramWidget::setChannelMode( ChannelMode mode )
{
    if ( m_channelMode == mode )
        return;
    m_channelMode = mode;
    if ( m_rasterLayer )
    {
        computeHistograms();
    }
    resetPiecewisePoints();
    update();
}

void HistogramWidget::setRgbBands( int rBand, int gBand, int bBand )
{
    m_redBand = rBand;
    m_greenBand = gBand;
    m_blueBand = bBand;
    if ( m_rasterLayer )
    {
        computeHistograms();
    }
    update();
}

void HistogramWidget::setCutoffs( double black, double white, double gamma )
{
    m_blackCutoff = black;
    m_whiteCutoff = white;
    m_gamma = std::clamp( gamma, 0.1, 10.0 );
    update();
}

void HistogramWidget::setEnablePiecewise( bool enable )
{
    m_enablePiecewise = enable;
    if ( m_enablePiecewise && m_piecewisePoints.isEmpty() )
        resetPiecewisePoints();
    update();
}

void HistogramWidget::setPiecewisePoints( const QVector<QPointF> &points )
{
    m_piecewisePoints = points;
    std::sort( m_piecewisePoints.begin(), m_piecewisePoints.end(), []( const QPointF &a, const QPointF &b ) {
        return a.x() < b.x();
    } );
    if ( m_piecewisePoints.size() >= 2 )
    {
        const BandData &data = activeBandData();
        m_piecewisePoints.front() = QPointF( data.minVal, 0.0 );
        m_piecewisePoints.back() = QPointF( data.maxVal, 255.0 );
    }
    update();
}

void HistogramWidget::resetPiecewisePoints()
{
    const BandData &data = activeBandData();
    m_piecewisePoints = {
        QPointF( data.minVal, 0.0 ),
        QPointF( data.maxVal, 255.0 )
    };
    m_selectedPiecewiseIndex = -1;
    update();
}

const HistogramWidget::BandData &HistogramWidget::activeBandData() const
{
    switch ( m_channelMode )
    {
      case ChannelMode::Red: return m_redData;
      case ChannelMode::Green: return m_greenData;
      case ChannelMode::Blue: return m_blueData;
      case ChannelMode::MasterRGB:
      case ChannelMode::SingleBand:
        return m_singleBandData;
    }
    return m_singleBandData;
}

QThreadPool *HistogramWidget::analysisThreadPool()
{
    static QThreadPool *s_pool = []() {
        auto *p = new QThreadPool();
        p->setMaxThreadCount( 2 );
        return p;
    }();
    return s_pool;
}

void HistogramWidget::computeHistograms()
{
    if ( !m_rasterLayer )
        return;

    const QString source = m_rasterLayer->source();
    if ( source.isEmpty() )
        return;

    // Check if required bands are all cached and valid
    bool allCached = m_bandCache.contains( m_band ) && m_bandCache[m_band].valid;
    if ( m_rasterLayer->bandCount() >= 3 )
    {
        allCached = allCached &&
                    m_bandCache.contains( m_redBand ) && m_bandCache[m_redBand].valid &&
                    m_bandCache.contains( m_greenBand ) && m_bandCache[m_greenBand].valid &&
                    m_bandCache.contains( m_blueBand ) && m_bandCache[m_blueBand].valid;
    }

    if ( allCached )
    {
        m_singleBandData = m_bandCache.value( m_band );
        if ( m_rasterLayer->bandCount() >= 3 )
        {
            m_redData = m_bandCache.value( m_redBand );
            m_greenData = m_bandCache.value( m_greenBand );
            m_blueData = m_bandCache.value( m_blueBand );
        }

        if ( m_blackCutoff == 0.0 && m_whiteCutoff == 255.0 && m_singleBandData.valid )
        {
            m_blackCutoff = m_singleBandData.minVal;
            m_whiteCutoff = m_singleBandData.maxVal;
        }

        if ( m_piecewisePoints.isEmpty() )
            resetPiecewisePoints();
        update();
        // Cached data is still fresh data for a channel/band switch: without
        // this signal consumers keep the previous channel's physical range
        // because no worker ever lands for the all-cached path.
        emit bandDataReady();
        return;
    }

    // Identify which bands need background computation
    std::vector<int> bandsToFetch;
    if ( !m_bandCache.contains( m_band ) || !m_bandCache[m_band].valid )
        bandsToFetch.push_back( m_band );
    if ( m_rasterLayer->bandCount() >= 3 )
    {
        if ( !m_bandCache.contains( m_redBand ) || !m_bandCache[m_redBand].valid )
            bandsToFetch.push_back( m_redBand );
        if ( !m_bandCache.contains( m_greenBand ) || !m_bandCache[m_greenBand].valid )
            bandsToFetch.push_back( m_greenBand );
        if ( !m_bandCache.contains( m_blueBand ) || !m_bandCache[m_blueBand].valid )
            bandsToFetch.push_back( m_blueBand );
    }
    std::sort( bandsToFetch.begin(), bandsToFetch.end() );
    bandsToFetch.erase( std::unique( bandsToFetch.begin(), bandsToFetch.end() ), bandsToFetch.end() );

    const uint64_t reqId = ++s_globalRequestId;
    {
        std::lock_guard<std::mutex> lock( s_reqMutex );
        s_activeRequests[this] = reqId;
    }

    m_scanError.clear();

    // #797: run the GDAL scan on the dedicated bounded scan pool (never the
    // global pool) and carry a cancellation generation — the worker exits at
    // band boundaries when a newer request supersedes it.
    const quint64 scanGeneration = sicnu::app::RsScanPool::instance().nextGeneration( this );
    m_scanGeneration = scanGeneration;
    QPointer<HistogramWidget> self = this;
    // Opaque owner key for worker-side bookkeeping: never dereferenced on the
    // worker thread, only compared as a map/set key. QPointer internals must
    // not be read from worker threads (destruction races on the GUI thread);
    // lifetime re-checks happen inside the qApp-marshaled completion below.
    const HistogramWidget *ownerKey = this;
    sicnu::app::RsScanPool::instance().pool().start( [self, ownerKey, source, reqId, bandsToFetch, scanGeneration]() {
        struct BandResult
        {
            int bandNum;
            BandData data;
        };
        std::vector<BandResult> results;

        GDALDatasetH ds = GDALOpen( source.toUtf8().constData(), GA_ReadOnly );
        if ( !ds )
        {
            // M0 (#882-era audit): a failed scan must never be silent — the
            // widget would keep stale/empty data with no explanation. Surface
            // the CPL error on the GUI thread; dropped if the widget died.
            const QString err = QStringLiteral( "%1 (%2)" )
                                    .arg( tr( "Cannot open raster" ),
                                          QString::fromUtf8( CPLGetLastErrorMsg() ) );
            // Marshal through qApp (never destroyed mid-process) and re-check
            // the QPointer on the GUI thread — reading self.data() here on the
            // worker thread would race the widget's GUI-thread destruction.
            QMetaObject::invokeMethod( qApp, [self, reqId, err]() {
                if ( !self || !self->isActiveRequest( reqId ) )
                    return;
                self->m_scanError = err;
                // M9: screen readers get the failure, not just the pixels.
                self->setAccessibleName( err );
                self->update();
            }, Qt::QueuedConnection );
            return;
        }

        for ( int bandNum : bandsToFetch )
        {
            // Cooperative cancellation (#797): abandon superseded scans at
            // band boundaries instead of monopolising a scan worker.
            if ( sicnu::app::RsScanPool::instance().isStale( scanGeneration, ownerKey ) )
            {
                GDALClose( ds );
                return;
            }
            {
                std::lock_guard<std::mutex> lock( s_reqMutex );
                auto it = s_activeRequests.find( ownerKey );
                if ( it == s_activeRequests.end() || it->second != reqId )
                {
                    GDALClose( ds );
                    return;
                }
            }
            BandData data;
            data.valid = false;
            GDALRasterBandH hBand = GDALGetRasterBand( ds, bandNum );
            if ( !hBand )
                continue;

            int bGotMin = 0, bGotMax = 0;
            double dfMin = GDALGetRasterMinimum( hBand, &bGotMin );
            double dfMax = GDALGetRasterMaximum( hBand, &bGotMax );

            if ( !bGotMin || !bGotMax || !std::isfinite( dfMin ) || !std::isfinite( dfMax ) || dfMax < dfMin )
            {
                double adfMinMax[2] = { 0.0, 0.0 };
                if ( GDALComputeRasterMinMax( hBand, TRUE, adfMinMax ) == CE_None
                     && std::isfinite( adfMinMax[0] ) && std::isfinite( adfMinMax[1] )
                     && adfMinMax[1] >= adfMinMax[0] )
                {
                    dfMin = adfMinMax[0];
                    dfMax = adfMinMax[1];
                }
            }

            // Keep ONE authoritative physical range. GDALGetRasterStatistics
            // writes its own min/max outputs; copying them into data only after
            // this call used to let the histogram request silently use a
            // different range from the axes/statistics row.
            double statMin = dfMin;
            double statMax = dfMax;
            double dfMean = std::numeric_limits<double>::quiet_NaN();
            double dfStdDev = std::numeric_limits<double>::quiet_NaN();
            const bool statsOk = GDALGetRasterStatistics( hBand, TRUE, TRUE,
                                                          &statMin, &statMax,
                                                          &dfMean, &dfStdDev ) == CE_None;
            if ( statsOk && std::isfinite( statMin ) && std::isfinite( statMax ) && statMax >= statMin )
            {
                dfMin = statMin;
                dfMax = statMax;
                data.mean = dfMean;
                data.stddev = dfStdDev;
            }

            data.minVal = dfMin;
            data.maxVal = dfMax;

            const int nBuckets = 256;
            GUIntBig panHistogram[256] = {};
            // Constant rasters have min == max. Do not invent the historical
            // 0..255 range: keep the truthful axes range and expand only the
            // histogram sampling interval by a tiny epsilon so GDAL can count
            // the constant pixels. An all-NoData band yields zero counts and
            // remains invalid instead of masquerading as 0..255 data.
            double histMin = dfMin;
            double histMax = dfMax;
            if ( !( histMax > histMin ) )
            {
                const double epsilon = std::max( 1e-6, std::abs( dfMin ) * 1e-6 );
                histMin -= epsilon;
                histMax += epsilon;
            }
            CPLErr err = GDALGetRasterHistogramEx( hBand, histMin, histMax, nBuckets,
                                                   panHistogram, FALSE, TRUE, nullptr, nullptr );

            data.histogram.resize( nBuckets );
            data.maxFreq = 0.0;
            data.binCount = nBuckets;

            double totalCount = 0.0;
            if ( err == CE_None )
            {
                for ( int i = 0; i < nBuckets; ++i )
                {
                    data.histogram[i] = static_cast<double>( panHistogram[i] );
                    totalCount += data.histogram[i];
                    if ( data.histogram[i] > data.maxFreq )
                        data.maxFreq = data.histogram[i];
                }
                data.valid = totalCount > 0.0 && std::isfinite( data.minVal ) && std::isfinite( data.maxVal );
            }
            results.push_back( { bandNum, std::move( data ) } );
        }

        GDALClose( ds );

        QMetaObject::invokeMethod( qApp, [self, reqId, results = std::move( results )]() mutable {
            if ( !self )
                return;

            {
                std::lock_guard<std::mutex> lock( s_reqMutex );
                auto it = s_activeRequests.find( self.data() );
                if ( it == s_activeRequests.end() || it->second != reqId )
                    return; // Stale request or canceled
            }

            self->m_scanError.clear();

            for ( auto &r : results )
            {
                if ( r.data.valid )
                    self->m_bandCache[r.bandNum] = std::move( r.data );
            }

            if ( self->m_bandCache.contains( self->m_band ) )
                self->m_singleBandData = self->m_bandCache[self->m_band];

            if ( self->m_rasterLayer && self->m_rasterLayer->bandCount() >= 3 )
            {
                if ( self->m_bandCache.contains( self->m_redBand ) )
                    self->m_redData = self->m_bandCache[self->m_redBand];
                if ( self->m_bandCache.contains( self->m_greenBand ) )
                    self->m_greenData = self->m_bandCache[self->m_greenBand];
                if ( self->m_bandCache.contains( self->m_blueBand ) )
                    self->m_blueData = self->m_bandCache[self->m_blueBand];
            }

            if ( self->m_blackCutoff == 0.0 && self->m_whiteCutoff == 255.0 && self->m_singleBandData.valid )
            {
                self->m_blackCutoff = self->m_singleBandData.minVal;
                self->m_whiteCutoff = self->m_singleBandData.maxVal;
            }

            if ( self->m_piecewisePoints.isEmpty() )
                self->resetPiecewisePoints();

            // Fresh data landed: tell anchored consumers the physical range
            // they cached at setRasterLayer/setBand time (when the scan had
            // not run yet) is now the real one.
            bool anyFresh = false;
            for ( const auto &r : results )
            {
                if ( r.data.valid )
                {
                    anyFresh = true;
                    break;
                }
            }
            if ( anyFresh )
                emit self->bandDataReady();

            self->update();
        }, Qt::QueuedConnection );
    } );
}

QRect HistogramWidget::getChartRect() const
{
    const int margin = 45;
    const int bottomMargin = 40;
    const int statsHeight = 25;
    return QRect( margin, 25, width() - margin - 20, height() - statsHeight - 25 - bottomMargin );
}

double HistogramWidget::valToX( double val, const QRect &chartRect ) const
{
    const BandData &data = activeBandData();
    double minV = data.minVal;
    double maxV = data.maxVal;
    if ( std::abs( maxV - minV ) < 1e-6 ) return chartRect.left();
    double ratio = ( val - minV ) / ( maxV - minV );
    return chartRect.left() + ratio * chartRect.width();
}

double HistogramWidget::xToVal( int x, const QRect &chartRect ) const
{
    const BandData &data = activeBandData();
    double minV = data.minVal;
    double maxV = data.maxVal;
    if ( chartRect.width() <= 0 )
        return minV;
    double ratio = static_cast<double>( x - chartRect.left() ) / chartRect.width();
    ratio = std::clamp( ratio, 0.0, 1.0 );
    return minV + ratio * ( maxV - minV );
}

double HistogramWidget::displayToY( double displayVal, const QRect &chartRect ) const
{
    double ratio = displayVal / 255.0;
    return chartRect.bottom() - ratio * chartRect.height();
}

double HistogramWidget::yToDisplay( int y, const QRect &chartRect ) const
{
    if ( chartRect.height() <= 0 )
        return 0.0;
    double ratio = static_cast<double>( chartRect.bottom() - y ) / chartRect.height();
    ratio = std::clamp( ratio, 0.0, 1.0 );
    return ratio * 255.0;
}

void HistogramWidget::paintEvent( QPaintEvent * )
{
    QPainter painter( this );
    painter.setRenderHint( QPainter::Antialiasing );

    QRect chartRect = getChartRect();
    QRect statsRect( chartRect.left(), height() - 25, chartRect.width(), 20 );

    const bool hasDisplayableData = ( m_channelMode == ChannelMode::MasterRGB )
        ? ( m_redData.valid || m_greenData.valid || m_blueData.valid )
        : activeBandData().valid;
    if ( !hasDisplayableData )
    {
        painter.setPen( palette().color( QPalette::Text ) );
        painter.setFont( QFont( "sans-serif", 11 ) );
        painter.drawText( rect(), Qt::AlignCenter,
                          m_rasterLayer ? tr( "No histogram data available" ) : tr( "No raster layer selected" ) );
        if ( !m_scanError.isEmpty() )
        {
            // Scan failure surfaces in the empty state — never silent.
            painter.setPen( QColor( 224, 96, 96 ) );
            painter.drawText( QRect( 0, height() / 2 + 16, width(), 24 ),
                              Qt::AlignHCenter | Qt::AlignTop, m_scanError );
        }
        return;
    }

    // Title & Real Data Bounds Indicator
    painter.setPen( palette().color( QPalette::Text ) );
    painter.setFont( QFont( "sans-serif", 10, QFont::Bold ) );
    QString title = ( m_channelMode == ChannelMode::MasterRGB ) ? tr( "RGB Combined Histogram" ) : tr( "Band %1 Histogram" ).arg( m_band );
    if ( m_rasterLayer )
        title = m_rasterLayer->name() + " — " + title;
    painter.drawText( QRect( chartRect.left(), 4, chartRect.width(), 20 ), Qt::AlignLeft | Qt::AlignVCenter, title );

    drawChart( painter, chartRect );

    if ( m_enablePiecewise )
    {
        drawPiecewiseCurve( painter, chartRect );
    }
    else
    {
        drawHandles( painter, chartRect );
    }

    drawStats( painter, statsRect );

    if ( !m_scanError.isEmpty() )
    {
        // A failed scan must never hide behind data from a previous band that
        // is still on screen (e.g. setBand() to a band GDAL cannot read).
        const QRect errRect( chartRect.left() + 4, chartRect.bottom() - 24,
                             chartRect.width() - 8, 20 );
        painter.fillRect( errRect, QColor( 28, 28, 30, 230 ) );
        painter.setPen( QColor( 224, 96, 96 ) );
        painter.drawText( errRect, Qt::AlignLeft | Qt::AlignVCenter, m_scanError );
    }
}

void HistogramWidget::drawChart( QPainter &painter, const QRect &chartRect )
{
    painter.fillRect( chartRect, QColor( 28, 28, 30 ) );
    painter.setPen( QPen( QColor( 70, 70, 75 ), 1 ) );
    painter.drawRect( chartRect.adjusted( 0, 0, -1, -1 ) );

    painter.setPen( QPen( QColor( 50, 50, 55 ), 1, Qt::DashLine ) );
    for ( int i = 1; i <= 4; ++i )
    {
        int y = chartRect.top() + chartRect.height() * i / 5;
        painter.drawLine( chartRect.left(), y, chartRect.right(), y );
    }

    drawBars( painter, chartRect );
    drawAxes( painter, chartRect );
}

void HistogramWidget::drawBars( QPainter &painter, const QRect &chartRect )
{
    if ( m_channelMode == ChannelMode::MasterRGB && m_redData.valid && m_greenData.valid && m_blueData.valid )
    {
        auto drawChannelBars = [&]( const BandData &data, const QColor &color ) {
            if ( data.binCount <= 0 || data.maxFreq <= 0.0 ) return;
            const double barWidth = static_cast<double>( chartRect.width() ) / data.binCount;
            for ( int i = 0; i < data.binCount; ++i )
            {
                double fraction = data.histogram[i] / data.maxFreq;
                int barHeight = static_cast<int>( fraction * chartRect.height() );
                if ( barHeight < 1 && data.histogram[i] > 0 ) barHeight = 1;
                int x = chartRect.left() + static_cast<int>( i * barWidth );
                int w = std::max( 1, static_cast<int>( ( i + 1 ) * barWidth ) - static_cast<int>( i * barWidth ) );
                int y = chartRect.bottom() - barHeight;

                painter.fillRect( x, y, w, barHeight, color );
            }
        };

        drawChannelBars( m_redData, QColor( 255, 77, 77, 120 ) );
        drawChannelBars( m_greenData, QColor( 77, 255, 77, 120 ) );
        drawChannelBars( m_blueData, QColor( 77, 148, 255, 120 ) );
    }
    else
    {
        const BandData &data = ( m_channelMode == ChannelMode::Red ) ? m_redData :
                               ( m_channelMode == ChannelMode::Green ) ? m_greenData :
                               ( m_channelMode == ChannelMode::Blue ) ? m_blueData : m_singleBandData;

        if ( data.binCount <= 0 || data.maxFreq <= 0.0 ) return;
        const double barWidth = static_cast<double>( chartRect.width() ) / data.binCount;

        QColor barColor( 100, 180, 255 );
        if ( m_channelMode == ChannelMode::Red ) barColor = QColor( 255, 90, 90 );
        else if ( m_channelMode == ChannelMode::Green ) barColor = QColor( 90, 220, 90 );
        else if ( m_channelMode == ChannelMode::Blue ) barColor = QColor( 90, 150, 255 );

        barColor.setAlpha( 210 );

        for ( int i = 0; i < data.binCount; ++i )
        {
            double fraction = data.histogram[i] / data.maxFreq;
            int barHeight = static_cast<int>( fraction * chartRect.height() );
            if ( barHeight < 1 && data.histogram[i] > 0 ) barHeight = 1;
            int x = chartRect.left() + static_cast<int>( i * barWidth );
            int w = std::max( 1, static_cast<int>( ( i + 1 ) * barWidth ) - static_cast<int>( i * barWidth ) );
            int y = chartRect.bottom() - barHeight;

            painter.fillRect( x, y, w, barHeight, barColor );
        }
    }
}

void HistogramWidget::drawAxes( QPainter &painter, const QRect &chartRect )
{
    painter.setPen( palette().color( QPalette::Text ) );
    painter.setFont( QFont( "sans-serif", 8 ) );

    const BandData &data = activeBandData();
    const double minV = data.minVal;
    const double maxV = data.maxVal;

    // Real Physical Data Bounds X Axis Labels
    int yLabel = chartRect.bottom() + 18;
    painter.drawText( chartRect.left(), yLabel, QString::number( minV, 'g', 5 ) );
    painter.drawText( chartRect.right() - 50, yLabel, QString::number( maxV, 'g', 5 ) );
}

void HistogramWidget::drawPiecewiseCurve( QPainter &painter, const QRect &chartRect )
{
    if ( m_piecewisePoints.size() < 2 ) return;

    QPen linePen( QColor( 255, 193, 7 ), 2 ); // Bright Amber Curve Line
    painter.setPen( linePen );

    for ( int i = 0; i < m_piecewisePoints.size() - 1; ++i )
    {
        double x1 = valToX( m_piecewisePoints[i].x(), chartRect );
        double y1 = displayToY( m_piecewisePoints[i].y(), chartRect );
        double x2 = valToX( m_piecewisePoints[i+1].x(), chartRect );
        double y2 = displayToY( m_piecewisePoints[i+1].y(), chartRect );
        painter.drawLine( QPointF( x1, y1 ), QPointF( x2, y2 ) );
    }

    // Draw control node circles (〇)
    for ( int i = 0; i < m_piecewisePoints.size(); ++i )
    {
        double px = valToX( m_piecewisePoints[i].x(), chartRect );
        double py = displayToY( m_piecewisePoints[i].y(), chartRect );

        QColor nodeColor = ( i == m_selectedPiecewiseIndex ) ? QColor( 255, 87, 34 ) : QColor( 255, 235, 59 );
        painter.setBrush( QBrush( nodeColor ) );
        painter.setPen( QPen( QColor( 0, 0, 0 ), 1.5 ) );
        painter.drawEllipse( QPointF( px, py ), 6, 6 );
    }
}

void HistogramWidget::drawHandles( QPainter &painter, const QRect &chartRect )
{
    int blackX = static_cast<int>( valToX( m_blackCutoff, chartRect ) );
    int whiteX = static_cast<int>( valToX( m_whiteCutoff, chartRect ) );

    double gammaRatio = std::pow( 0.5, 1.0 / m_gamma );
    double gammaVal = m_blackCutoff + gammaRatio * ( m_whiteCutoff - m_blackCutoff );
    int gammaX = static_cast<int>( valToX( gammaVal, chartRect ) );

    int handleY = chartRect.bottom() + 2;

    QPolygon blackTriangle;
    blackTriangle << QPoint( blackX, handleY )
                  << QPoint( blackX - 7, handleY + 12 )
                  << QPoint( blackX + 7, handleY + 12 );
    painter.setBrush( QBrush( QColor( 0, 0, 0 ) ) );
    painter.setPen( QPen( QColor( 255, 255, 255 ), 1 ) );
    painter.drawPolygon( blackTriangle );

    QPolygon gammaTriangle;
    gammaTriangle << QPoint( gammaX, handleY )
                  << QPoint( gammaX - 7, handleY + 12 )
                  << QPoint( gammaX + 7, handleY + 12 );
    painter.setBrush( QBrush( QColor( 140, 140, 140 ) ) );
    painter.setPen( QPen( QColor( 255, 255, 255 ), 1 ) );
    painter.drawPolygon( gammaTriangle );

    QPolygon whiteTriangle;
    whiteTriangle << QPoint( whiteX, handleY )
                  << QPoint( whiteX - 7, handleY + 12 )
                  << QPoint( whiteX + 7, handleY + 12 );
    painter.setBrush( QBrush( QColor( 255, 255, 255 ) ) );
    painter.setPen( QPen( QColor( 0, 0, 0 ), 1 ) );
    painter.drawPolygon( whiteTriangle );
}

void HistogramWidget::drawStats( QPainter &painter, const QRect &statsRect )
{
    const BandData &data = activeBandData();
    painter.setPen( QColor( 180, 180, 185 ) );
    painter.setFont( QFont( "sans-serif", 8 ) );
    QString statsStr = tr( "Real Data Range: [%1 ~ %2] | Mean: %3" )
                           .arg( data.minVal, 0, 'g', 5 )
                           .arg( data.maxVal, 0, 'g', 5 )
                           .arg( data.mean, 0, 'g', 5 );
    painter.drawText( statsRect, Qt::AlignLeft | Qt::AlignVCenter, statsStr );
}

int HistogramWidget::hitTestPiecewisePoint( const QPoint &pos ) const
{
    QRect chartRect = getChartRect();
    for ( int i = 0; i < m_piecewisePoints.size(); ++i )
    {
        double px = valToX( m_piecewisePoints[i].x(), chartRect );
        double py = displayToY( m_piecewisePoints[i].y(), chartRect );
        double distSq = ( pos.x() - px ) * ( pos.x() - px ) + ( pos.y() - py ) * ( pos.y() - py );
        if ( distSq <= 64.0 ) // 8px radius
        {
            return i;
        }
    }
    return -1;
}

HistogramWidget::ActiveHandle HistogramWidget::hitTestHandle( const QPoint &pos ) const
{
    if ( m_enablePiecewise )
    {
        int idx = hitTestPiecewisePoint( pos );
        if ( idx >= 0 ) return ActiveHandle::PiecewisePoint;
        return ActiveHandle::None;
    }

    QRect chartRect = getChartRect();
    int handleY = chartRect.bottom() + 2;

    int blackX = static_cast<int>( valToX( m_blackCutoff, chartRect ) );
    int whiteX = static_cast<int>( valToX( m_whiteCutoff, chartRect ) );

    double gammaRatio = std::pow( 0.5, 1.0 / m_gamma );
    double gammaVal = m_blackCutoff + gammaRatio * ( m_whiteCutoff - m_blackCutoff );
    int gammaX = static_cast<int>( valToX( gammaVal, chartRect ) );

    if ( pos.y() >= handleY - 2 && pos.y() <= handleY + 16 )
    {
        if ( std::abs( pos.x() - blackX ) <= 8 ) return ActiveHandle::Black;
        if ( std::abs( pos.x() - gammaX ) <= 8 ) return ActiveHandle::Gamma;
        if ( std::abs( pos.x() - whiteX ) <= 8 ) return ActiveHandle::White;
    }
    return ActiveHandle::None;
}

void HistogramWidget::mousePressEvent( QMouseEvent *event )
{
    QRect chartRect = getChartRect();

    if ( m_enablePiecewise )
    {
        int idx = hitTestPiecewisePoint( event->pos() );
        if ( event->button() == Qt::LeftButton )
        {
            if ( idx >= 0 )
            {
                m_selectedPiecewiseIndex = idx;
                m_isDragging = true;
                m_activeHandle = ActiveHandle::PiecewisePoint;
                update();
            }
        }
        else if ( event->button() == Qt::RightButton )
        {
            // Delete intermediate point on right click
            if ( idx > 0 && idx < m_piecewisePoints.size() - 1 )
            {
                m_piecewisePoints.removeAt( idx );
                m_selectedPiecewiseIndex = -1;
                update();
                emit piecewisePointsChanged( m_piecewisePoints );
            }
        }
        return;
    }

    if ( event->button() == Qt::LeftButton )
    {
        m_activeHandle = hitTestHandle( event->pos() );
        if ( m_activeHandle != ActiveHandle::None )
        {
            m_isDragging = true;
            setCursor( Qt::SizeHorCursor );
        }
    }
}

void HistogramWidget::mouseDoubleClickEvent( QMouseEvent *event )
{
    if ( m_enablePiecewise && event->button() == Qt::LeftButton )
    {
        QRect chartRect = getChartRect();
        if ( chartRect.contains( event->pos() ) )
        {
            double newX = xToVal( event->pos().x(), chartRect );
            double newY = yToDisplay( event->pos().y(), chartRect );

            m_piecewisePoints.append( QPointF( newX, newY ) );
            std::sort( m_piecewisePoints.begin(), m_piecewisePoints.end(), []( const QPointF &a, const QPointF &b ) {
                return a.x() < b.x();
            } );

            update();
            emit piecewisePointsChanged( m_piecewisePoints );
        }
    }
}

void HistogramWidget::mouseMoveEvent( QMouseEvent *event )
{
    QRect chartRect = getChartRect();

    if ( m_enablePiecewise && m_isDragging && m_selectedPiecewiseIndex >= 0 )
    {
        const BandData &data = activeBandData();
        double valX = xToVal( event->pos().x(), chartRect );
        double valY = yToDisplay( event->pos().y(), chartRect );

        // Constrain X between neighboring points
        if ( m_selectedPiecewiseIndex == 0 )
        {
            valX = data.minVal;
            valY = 0.0;
        }
        else if ( m_selectedPiecewiseIndex == m_piecewisePoints.size() - 1 )
        {
            valX = data.maxVal;
            valY = 255.0;
        }
        else
        {
            double minBound = m_piecewisePoints[m_selectedPiecewiseIndex - 1].x() + 0.001;
            double maxBound = m_piecewisePoints[m_selectedPiecewiseIndex + 1].x() - 0.001;
            valX = std::clamp( valX, minBound, maxBound );
        }

        m_piecewisePoints[m_selectedPiecewiseIndex] = QPointF( valX, valY );
        // Preview only while dragging — commit to the layer on mouse release.
        // Emitting on every move re-sets the live renderer and races map jobs.
        update();
        return;
    }

    if ( m_isDragging && m_activeHandle != ActiveHandle::None )
    {
        double val = xToVal( event->pos().x(), chartRect );
        if ( m_activeHandle == ActiveHandle::Black )
        {
            m_blackCutoff = std::min( val, m_whiteCutoff - 0.001 );
        }
        else if ( m_activeHandle == ActiveHandle::White )
        {
            m_whiteCutoff = std::max( val, m_blackCutoff + 0.001 );
        }
        else if ( m_activeHandle == ActiveHandle::Gamma )
        {
            double ratio = ( val - m_blackCutoff ) / std::max( 0.001, m_whiteCutoff - m_blackCutoff );
            ratio = std::clamp( ratio, 0.05, 0.95 );
            m_gamma = std::clamp( std::log( 0.5 ) / std::log( ratio ), 0.1, 10.0 );
        }
        // Preview only; commit on release.
        update();
    }
    else
    {
        ActiveHandle h = hitTestHandle( event->pos() );
        if ( h != ActiveHandle::None )
            setCursor( Qt::SizeHorCursor );
        else
            unsetCursor();
    }
}

void HistogramWidget::mouseReleaseEvent( QMouseEvent *event )
{
    if ( event->button() == Qt::LeftButton )
    {
        if ( m_isDragging )
        {
            if ( m_enablePiecewise && m_selectedPiecewiseIndex >= 0 )
                emit piecewisePointsChanged( m_piecewisePoints );
            else if ( m_activeHandle != ActiveHandle::None )
                emit cutoffsChanged( m_blackCutoff, m_whiteCutoff, m_gamma );
        }
        m_isDragging = false;
        m_activeHandle = ActiveHandle::None;
        unsetCursor();
    }
}
