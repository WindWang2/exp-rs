// cross_section_widget.cpp — Cross-Section Profile Widget
#include "cross_section_widget.h"
#include "rs_scan_pool.h"
#include "core/sicnu_logging.h"

#include <qgsrasterlayer.h>
#include <qgsrasterdataprovider.h>
#include <qgspointxy.h>

#include <QMetaObject>
#include <QPainter>
#include <QPalette>
#include <QPointer>
#include <QScrollBar>
#include <QFont>
#include <QFontMetrics>

#include <gdal.h>
#include <algorithm>
#include <cmath>

CrossSectionWidget::CrossSectionWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(320, 200);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

CrossSectionWidget::~CrossSectionWidget()
{
    // #1790: stop the in-flight sampling when the widget dies — the landing
    // is dropped by the QPointer anyway; this ends the work itself (#797).
    if (m_scanGeneration)
        sicnu::app::RsScanPool::instance().cancel(m_scanGeneration, this);
}

void CrossSectionWidget::setRasterLayer(QgsRasterLayer *layer)
{
    // A layer switch invalidates any sampling still in flight for the old
    // source: its landing must not repaint over the new layer's state.
    ++m_requestEpoch;
    m_rasterLayer = layer;
    clear();
}

void CrossSectionWidget::extractProfile(const QgsPointXY &start, const QgsPointXY &end)
{
    // #1790: this used to GDALOpen + per-sample GDALRasterIO on the GUI
    // thread — a network-backed or long transect froze the event loop for
    // the whole read. The sampling now runs on the bounded scan pool
    // (#797, RoiStatisticsWidget pattern): plain values cross the thread
    // boundary, the result lands through the application event loop, and a
    // newer request (or widget death) drops it.
    if (!m_rasterLayer || !m_rasterLayer->dataProvider())
        return;

    const QString source = m_rasterLayer->source();
    if (source.isEmpty())
        return;

    m_values.clear();
    m_distances.clear();
    m_hasData = false;
    m_layerName = m_rasterLayer->name();
    update();

    const quint64 requestId = ++m_requestEpoch;
    const quint64 scanGeneration =
        sicnu::app::RsScanPool::instance().nextGeneration(this);
    m_scanGeneration = scanGeneration;
    QPointer<CrossSectionWidget> self(this);
    // Owner key captured on the GUI thread (isStale's map is keyed by raw
    // address — reading QPointer internals off-thread would race).
    const void *ownerKey = static_cast<const void *>(this);

    sicnu::app::RsScanPool::instance().pool().start(
        [self, ownerKey, source, start, end, requestId, scanGeneration]() {
            QVector<double> values;
            QVector<double> distances;
            QString error;

            if (start == end)
            {
                error = tr("Profile start and end points must differ.");
            }
            else
            {
                GDALDatasetH ds = GDALOpen(source.toUtf8().constData(), GA_ReadOnly);
                if (!ds)
                {
                    error = tr("Cannot open raster for cross-section sampling.");
                }
                else
                {
                    GDALRasterBandH band = GDALGetRasterBand(ds, 1);
                    if (!band)
                    {
                        error = tr("Raster has no first band for cross-section sampling.");
                    }
                    else
                    {
                        double gt[6] = {0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
                        if (GDALGetGeoTransform(ds, gt) != CE_None)
                        {
                            error = tr("Raster has no valid geotransform.");
                        }
                        else
                        {
                            double invGt[6] = {0.0, 1.0, 0.0, 0.0, 0.0, 1.0};
                            if (!GDALInvGeoTransform(gt, invGt))
                            {
                                error = tr("Raster geotransform is not invertible.");
                            }
                            else
                            {
                                const double sx = invGt[0] + start.x() * invGt[1] + start.y() * invGt[2];
                                const double sy = invGt[3] + start.x() * invGt[4] + start.y() * invGt[5];
                                const double ex = invGt[0] + end.x() * invGt[1] + end.y() * invGt[2];
                                const double ey = invGt[3] + end.x() * invGt[4] + end.y() * invGt[5];

                                const double dx = ex - sx;
                                const double dy = ey - sy;
                                const double length = std::sqrt(dx * dx + dy * dy);
                                constexpr int kMaxProfileSamples = 10000;
                                // UI3-03-F05: clamp in the double domain BEFORE
                                // the int conversion — a transect longer than
                                // INT_MAX pixels (a huge sparse VRT) made the
                                // float→int conversion undefined; a degenerate
                                // inverse geotransform (NaN/inf) folds to the
                                // minimum instead of the same UB.
                                const int steps = static_cast<int>(
                                    std::isfinite(length)
                                        ? std::clamp(std::ceil(length), 2.0,
                                                     static_cast<double>(kMaxProfileSamples))
                                        : 2.0);

                                values.resize(steps);
                                distances.resize(steps);

                                const double totalDist =
                                    std::sqrt((end.x() - start.x()) * (end.x() - start.x()) +
                                              (end.y() - start.y()) * (end.y() - start.y()));
                                const int W = GDALGetRasterXSize(ds);
                                const int H = GDALGetRasterYSize(ds);
                                int hasNoData = 0;
                                const double noDataValue = GDALGetRasterNoDataValue(band, &hasNoData);

                                for (int i = 0; i < steps; ++i)
                                {
                                    // Cooperative cancellation every 16 samples
                                    // (review S2/S3): on a remote COG each sample
                                    // can be its own range request — a superseded
                                    // request or widget death must stop the reads
                                    // quickly, not after 128 network round trips.
                                    if ((i & 15) == 0 &&
                                        sicnu::app::RsScanPool::instance().isStale(scanGeneration, ownerKey))
                                    {
                                        GDALClose(ds);
                                        return;
                                    }
                                    const double t = static_cast<double>(i) / (steps - 1);
                                    const int ix = static_cast<int>(sx + t * dx);
                                    const int iy = static_cast<int>(sy + t * dy);
                                    values[i] = std::numeric_limits<double>::quiet_NaN();
                                    if (ix >= 0 && ix < W && iy >= 0 && iy < H)
                                    {
                                        double val = 0.0;
                                        if (GDALRasterIO(band, GF_Read, ix, iy, 1, 1, &val, 1, 1,
                                                         GDT_Float64, 0, 0) == CE_None)
                                        {
                                            const bool isNoData = hasNoData && std::isfinite(noDataValue)
                                                && (val == noDataValue
                                                    || val == static_cast<double>(static_cast<float>(noDataValue)));
                                            if (!isNoData)
                                                values[i] = val;
                                        }
                                    }
                                    distances[i] = t * totalDist;
                                }
                            }
                        }
                    }
                    GDALClose(ds);
                }
            }

            // One marshalled hop onto the GUI thread; dropped when the
            // widget (or its request) is already gone.
            QMetaObject::invokeMethod(qApp, [self, requestId, values, distances, error]() {
                if (self)
                    self->landProfile(requestId, values, distances, error);
            });
        });
}

void CrossSectionWidget::landProfile(quint64 requestId, const QVector<double> &values,
                                     const QVector<double> &distances, const QString &error)
{
    if (requestId != m_requestEpoch)
        return; // superseded by a newer extractProfile / layer switch

    m_values = values;
    m_distances = distances;
    m_profileError = error;

    m_minValue = std::numeric_limits<double>::max();
    m_maxValue = std::numeric_limits<double>::lowest();
    bool anyFinite = false;
    for (double v : m_values)
    {
        if (!std::isfinite(v))
            continue;
        anyFinite = true;
        m_minValue = std::min(m_minValue, v);
        m_maxValue = std::max(m_maxValue, v);
    }

    m_hasData = anyFinite;
    if (!m_hasData && m_profileError.isEmpty())
        m_profileError = tr("No valid pixels along the profile.");
    update();

    SICNU_LOG_INFO(SicnuLogTags::Widgets,
                   QString("Cross-section profile extracted: %1 points").arg(m_values.size()));
}

void CrossSectionWidget::clear()
{
    ++m_requestEpoch;
    m_values.clear();
    m_distances.clear();
    m_profileError.clear();
    m_hasData = false;
    update();
}


// Low-alpha text color stays a few steps off the base in either theme.
static QColor gridLineColor( const QPalette &pal )
{
    QColor c = pal.color( QPalette::Text );
    c.setAlpha( 40 );
    return c;
}

void CrossSectionWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), palette().color(QPalette::Window));

    if (!m_hasData) {
        painter.setPen(palette().color(QPalette::PlaceholderText));
        painter.setFont(QFont("sans-serif", 11));
        painter.drawText(rect(), Qt::AlignCenter,
                         !m_profileError.isEmpty()
                             ? m_profileError
                             : (m_rasterLayer
                                    ? tr("Click two points on map to create cross-section")
                                    : tr("Select a raster layer first")));
        return;
    }

    QRect chartRect(60, 30, width() - 80, height() - 60);
    drawChart(painter, chartRect);
}

void CrossSectionWidget::drawChart(QPainter &painter, const QRect &chartRect)
{
    // Background
    painter.fillRect(chartRect, palette().color(QPalette::Base));
    painter.setPen(QPen(palette().color(QPalette::Mid), 1));
    painter.drawRect(chartRect.adjusted(0, 0, -1, -1));

    // Grid lines
    painter.setPen(QPen(gridLineColor(palette()), 1, Qt::DashLine));
    for (int i = 1; i <= 4; ++i) {
        int y = chartRect.top() + chartRect.height() * i / 5;
        painter.drawLine(chartRect.left(), y, chartRect.right(), y);
    }

    drawAxes(painter, chartRect);

    // Draw profile line
    if (m_values.size() < 2) return;

    const double valueRange = m_maxValue - m_minValue;
    const bool constantProfile = valueRange <= 0.0;
    const double maxDistance = m_distances.isEmpty() ? 0.0 : m_distances.last();
    if (!(maxDistance > 0.0)) return;

    QVector<QPoint> points;
    QVector<int> pointBands;
    for (int i = 0; i < m_values.size(); ++i) {
        if (!std::isfinite(m_values[i]))
            continue;
        const double xFrac = m_distances[i] / maxDistance;
        const double yFrac = constantProfile ? 0.5 : (m_values[i] - m_minValue) / valueRange;

        const int px = chartRect.left() + static_cast<int>(xFrac * chartRect.width());
        const int py = chartRect.bottom() - static_cast<int>(yFrac * chartRect.height());
        points.append(QPoint(px, py));
        pointBands.append(i);
    }

    painter.setPen(QPen(QColor(66, 133, 244), 2));
    for (int i = 0; i < points.size() - 1; ++i) {
        if (pointBands[i + 1] == pointBands[i] + 1)
            painter.drawLine(points[i], points[i + 1]);
    }
    for (const QPoint &point : points)
        painter.drawEllipse(point, 2, 2);

    // Title
    painter.setPen(palette().color(QPalette::Text));
    painter.setFont(QFont("sans-serif", 10, QFont::Bold));
    painter.drawText(QRect(60, 0, width() - 80, 18), Qt::AlignLeft | Qt::AlignVCenter,
                     tr("Cross-Section — %1").arg(m_layerName));
}

void CrossSectionWidget::drawAxes(QPainter &painter, const QRect &chartRect)
{
    painter.setPen(palette().color(QPalette::Text));
    painter.setFont(QFont("sans-serif", 8));

    // X axis labels (distance)
    for (int i = 0; i <= 4; ++i) {
        double dist = m_distances.last() * i / 4;
        int x = chartRect.left() + chartRect.width() * i / 4;
        painter.drawText(x - 15, chartRect.bottom() + 15, QString::number(dist, 'f', 1));
    }

    // Y axis labels (value)
    for (int i = 0; i <= 4; ++i) {
        double val = m_minValue + (m_maxValue - m_minValue) * i / 4;
        int y = chartRect.bottom() - chartRect.height() * i / 4;
        painter.drawText(chartRect.left() - 45, y + 4, QString::number(val, 'f', 1));
    }

    // Axis titles
    painter.setFont(QFont("sans-serif", 9));
    painter.drawText(chartRect.left() + chartRect.width() / 2 - 20, height() - 5, tr("Distance"));
}
