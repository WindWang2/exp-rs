// src/app/widgets/histogram_widget.h
#pragma once

#include <QWidget>
#include <QPointer>
#include <QVector>
#include <QPointF>
#include <QString>
#include <QColor>

#include <qgsrasterlayer.h>

class QColor;
class QThreadPool;

typedef void *GDALDatasetH;

/**
 * \brief Interactive Photoshop-style Raster Histogram Widget.
 *
 * Supports Real Physical Data Ranges (16-bit / 32-bit Float), Multi-channel RGB/Grayscale,
 * Photoshop Level Cut-off Handles (Black, Gamma, White), and Piecewise Linear Stretch (分段线性拉伸)
 * with interactive control point handles ($\bigcirc$).
 */
class HistogramWidget : public QWidget
{
    Q_OBJECT

public:
    /// Dedicated, bounded thread pool for raster analysis (#797).
    static QThreadPool *analysisThreadPool();

    enum class ChannelMode
    {
        MasterRGB,
        Red,
        Green,
        Blue,
        SingleBand
    };

    explicit HistogramWidget( QWidget *parent = nullptr );
    ~HistogramWidget() override;

    void setRasterLayer( QgsRasterLayer *layer );
    void setBand( int bandNumber );

    void setChannelMode( ChannelMode mode );
    ChannelMode channelMode() const { return m_channelMode; }

    void setRgbBands( int rBand, int gBand, int bBand );

    double blackCutoff() const { return m_blackCutoff; }
    double whiteCutoff() const { return m_whiteCutoff; }
    double gamma() const { return m_gamma; }

    void setCutoffs( double black, double white, double gamma );

    // Piecewise Linear Stretch Control Points
    bool isPiecewiseEnabled() const { return m_enablePiecewise; }
    void setEnablePiecewise( bool enable );
    void setPiecewisePoints( const QVector<QPointF> &points );
    void resetPiecewisePoints();
    QVector<QPointF> piecewisePoints() const { return m_piecewisePoints; }

    QgsRasterLayer *rasterLayer() const { return m_rasterLayer.data(); }
    int band() const { return m_band; }

    double realDataMin() const { return activeBandData().minVal; }
    double realDataMax() const { return activeBandData().maxVal; }

    QSize minimumSizeHint() const override { return QSize( 340, 240 ); }
    QSize sizeHint() const override { return QSize( 540, 360 ); }

Q_SIGNALS:
    void cutoffsChanged( double black, double white, double gamma );
    void piecewisePointsChanged( const QVector<QPointF> &points );
    /// Emitted on the GUI thread when an async scan landed fresh BandData in
    /// the cache. Anchored consumers (e.g. HistogramStretchWidget min/max
    /// spinboxes) re-read realDataMin()/realDataMax() instead of staying on
    /// the pre-scan 0..255 placeholder range.
    void bandDataReady();

protected:
    void paintEvent( QPaintEvent *event ) override;
    void mousePressEvent( QMouseEvent *event ) override;
    void mouseMoveEvent( QMouseEvent *event ) override;
    void mouseReleaseEvent( QMouseEvent *event ) override;
    void mouseDoubleClickEvent( QMouseEvent *event ) override;

private:
    struct BandData
    {
        QVector<double> histogram;
        int binCount = 0;
        double minVal = 0.0;
        double maxVal = 255.0;
        double maxFreq = 0.0;
        double mean = 0.0;
        double stddev = 0.0;
        bool valid = false;
    };

    enum class ActiveHandle
    {
        None,
        Black,
        Gamma,
        White,
        PiecewisePoint
    };

    void computeHistograms();
    void drawChart( QPainter &painter, const QRect &chartRect );
    void drawAxes( QPainter &painter, const QRect &chartRect );
    void drawBars( QPainter &painter, const QRect &chartRect );
    void drawHandles( QPainter &painter, const QRect &chartRect );
    void drawPiecewiseCurve( QPainter &painter, const QRect &chartRect );
    void drawStats( QPainter &painter, const QRect &statsRect );
    void closeDataset();
    /// Invalidate every cached BandData and the cutoffs/piecewise state derived
    /// from it, so a newly bound layer can never show the previous layer's
    /// histogram under its own title.
    void clearBandData();
    const BandData &activeBandData() const;
    /// True when @p reqId is still the widget's in-flight scan (GUI-thread only).
    bool isActiveRequest( uint64_t reqId ) const;

    QRect getChartRect() const;
    ActiveHandle hitTestHandle( const QPoint &pos ) const;
    int hitTestPiecewisePoint( const QPoint &pos ) const;

    double valToX( double val, const QRect &chartRect ) const;
    double xToVal( int x, const QRect &chartRect ) const;
    double displayToY( double displayVal, const QRect &chartRect ) const;
    double yToDisplay( int y, const QRect &chartRect ) const;

    QPointer<QgsRasterLayer> m_rasterLayer;
    QString m_rasterLayerId;
    int m_band = 1;
    int m_redBand = 1;
    int m_greenBand = 2;
    int m_blueBand = 3;

    ChannelMode m_channelMode = ChannelMode::SingleBand;

    GDALDatasetH m_cachedDataset = nullptr;
    QString m_cachedSource;
    QMap<int, BandData> m_bandCache;

    BandData m_singleBandData;
    BandData m_redData;
    BandData m_greenData;
    BandData m_blueData;

    // Interactive Level cut-offs (in physical pixel value space)
    double m_blackCutoff = 0.0;
    double m_whiteCutoff = 255.0;
    double m_gamma = 1.0;

    // Piecewise Linear Stretch Control Points (x = pixel value, y = output 0..255)
    bool m_enablePiecewise = false;
    QVector<QPointF> m_piecewisePoints;
    int m_selectedPiecewiseIndex = -1;

    ActiveHandle m_activeHandle = ActiveHandle::None;
    bool m_isDragging = false;

    // #797: scan-pool generation of the in-flight request (canceled when the
    // dataset/cache is released so the bounded pool stops reading GDAL
    // sources for a widget that is gone).
    quint64 m_scanGeneration = 0;

  public:
    /// Last scan failure surfaced by the worker (empty = no error). The
    /// worker marshals this onto the GUI thread; failures are never silent.
    QString lastError() const { return m_scanError; }

  private:
    QString m_scanError;
};
