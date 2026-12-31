// roi_statistics_widget.h — ROI Statistics Analysis Widget
#pragma once

#include <QPointer>
#include <QWidget>
#include <QVector>

#include <atomic>
#include <cstdint>
#include <memory>

class QTableWidget;
class QPushButton;
class QLabel;
class QgsRasterLayer;
class QgsVectorLayer;
class QThreadPool;

/**
 * Widget for computing and displaying statistics for selected ROIs.
 * Shows min, max, mean, stddev, histogram per band for the selected region.
 */
class RoiStatisticsWidget : public QWidget
{
    Q_OBJECT

public:
    explicit RoiStatisticsWidget(QWidget *parent = nullptr);
    ~RoiStatisticsWidget() override;

    /// Dedicated, bounded thread pool for raster analysis (#797).
    static QThreadPool *analysisThreadPool();

    void setRasterLayer(QgsRasterLayer *layer);
    void setRoiLayer(QgsVectorLayer *roiLayer);

    /** Compute statistics for the current ROI. */
    void computeStatistics();

    struct BandStats {
        double min = 0.0;
        double max = 0.0;
        double mean = 0.0;
        double stddev = 0.0;
        int pixelCount = 0;
    };

    /** Return the computed statistics for each band. */
    QVector<BandStats> statistics() const { return m_stats; }

private:
    void setupUi();
    void updateTable();

    QTableWidget *m_statsTable = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QPushButton *m_exportBtn = nullptr;
    QPushButton *m_refreshBtn = nullptr;

    // QPointer so the references null automatically when a layer is removed
    // from the project (perf/architecture goal §13: layer-remove lifetime safety).
    // computeStatistics null-checks before dereferencing.
    QPointer<QgsRasterLayer> m_rasterLayer;
    QPointer<QgsVectorLayer> m_roiLayer;

    QVector<BandStats> m_stats;

    // Async compute state (#625): epoch invalidates in-flight results when a
    // newer request starts or the widget is destroyed; m_computing guards
    // double-submit (Refresh is disabled while running).
    // Atomic: pool worker threads read this between band checkpoints while
    // the GUI thread may start a newer request (M0 audit F4 — data race).
    // UI3-03-F02: the epoch lives in shared state the worker captures by
    // value — a worker that dereferenced the widget (`self->m_requestEpoch`)
    // raced the GUI thread destroying the panel between the `!self` check
    // and the read. The worker now never touches the widget; `self` is only
    // dereferenced inside GUI-thread callbacks.
    std::shared_ptr<std::atomic<uint64_t>> m_requestEpoch =
        std::make_shared<std::atomic<uint64_t>>( 0 );
    // #797: scan-pool generation of the in-flight request (canceled in the
    // destructor so the bounded pool stops reading GDAL sources for a dead
    // widget).
    quint64 m_scanGeneration = 0;
    bool m_computing = false;
};
