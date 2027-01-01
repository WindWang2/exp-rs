/***************************************************************************
                         rsrasterhistogramwidget.h
                         -------------------------
    begin                : January 2027
    copyright            : (C) 2027 by the SICNU GEO RS project
    email                : dev@example.invalid
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/
#ifndef RSRASTERHISTOGRAMWIDGET_H
#define RSRASTERHISTOGRAMWIDGET_H

#include "qgis_gui.h"
#include "qgis_sip.h"

#include "qgsrasterbandstats.h"
#include "qgsrasterhistogram.h"

#include <QPointer>
#include <QWidget>

#include <atomic>
#include <memory>

class QComboBox;
class QLabel;
class QTableWidget;
class QgsRasterBlockFeedback;
class QgsRasterLayer;
class QgsRasterRendererWidget;
class RsRasterHistogramChart;

template <typename T> class QFutureWatcher;

/**
 * \ingroup gui
 * \brief Fully computed histogram and band statistics for one raster band.
 *
 * This is the value transferred from the background worker to the GUI thread;
 * \a valid is TRUE only when both the provider histogram and the provider
 * band statistics completed without cancellation.
 *
 * \since QGIS 3.40
 */
struct GUI_EXPORT RsRasterHistogramSummary
{
    //! TRUE when the summary carries a complete, uncanceled computation
    bool valid = false;

    //! GDAL band number (starts at 1)
    int bandNumber = 0;

    //! Number of histogram bins requested
    int binCount = 0;

    //! Bin range actually used for binning (may be widened for constant bands)
    double histogramMinimum = 0.0;
    double histogramMaximum = 0.0;

    //! Counts per bin; NoData cells are excluded by the provider interface
    QVector<int> bins;

    //! Number of valid (non NoData) cells, as reported by provider bandStatistics
    qlonglong validCellCount = 0;

    //! Band statistics exactly as reported by QgsRasterInterface::bandStatistics()
    double minimumValue = 0.0;
    double maximumValue = 0.0;
    double mean = 0.0;
    double stdDev = 0.0;
};

/**
 * \ingroup gui
 * \brief QPainter histogram page for raster layers (VD-07-F03).
 *
 * Replaces the Qwt-based QgsRasterHistogramWidget: bin counts and band
 * statistics are computed by the raster data provider on a worker thread
 * (QtConcurrent), drawn with QPainter using palette roles only, and both the
 * layer and this widget can be destroyed mid-computation safely (cancellation
 * joins the worker before the provider is released).
 *
 * Threading contract: the widget and its layer are GUI-thread objects. The
 * worker reads the layer's data provider; layer deletion (which emits
 * willBeDeleted() before the provider is released) or widget destruction
 * cancels and joins the worker first.
 *
 * \since QGIS 3.40
 */
class GUI_EXPORT RsRasterHistogramWidget : public QWidget
{
    Q_OBJECT

  public:
    /**
     * Constructor for RsRasterHistogramWidget for the specified raster \a layer.
     */
    RsRasterHistogramWidget( QgsRasterLayer *layer, QWidget *parent SIP_TRANSFERTHIS = nullptr );

    ~RsRasterHistogramWidget() override;

    /**
     * Called by the properties dialog when this page becomes visible (\a active
     * = TRUE) or is left. Deactivation cancels any running computation; the
     * next activation recomputes if no summary is available yet.
     */
    void setActive( bool active );

    /**
     * Stores the renderer context shown in the properties dialog. Kept for the
     * dialog call-site; this widget performs no min/max writeback.
     */
    void setRendererWidget( const QString &name, QgsRasterRendererWidget *rendererWidget = nullptr );

    /**
     * Returns the layer currently associated with this widget.
     */
    QgsRasterLayer *layer() const;

    /**
     * Selects the band shown (GDAL band number, starts at 1) and recomputes.
     */
    void setBand( int bandNumber );

    //! Returns the selected band number (starts at 1).
    int band() const { return mBand; }

    /**
     * Sets the histogram bin count; values outside [16, 256] are clamped.
     * Recomputes.
     */
    void setBinCount( int binCount );

    //! Returns the histogram bin count.
    int binCount() const { return mBinCount; }

    /**
     * Schedules a fresh background computation, canceling any running one.
     * Results arrive asynchronously via statisticsUpdated().
     */
    void refresh();

    /**
     * Cancels a running computation and waits for the worker to finish. Safe
     * to call repeatedly; never blocks the GUI thread longer than the current
     * provider block read.
     */
    void cancelCompute();

    /**
     * Returns the most recent completed summary. When invalidated (canceled
     * computation, band change), valid() is FALSE until statisticsUpdated().
     */
    const RsRasterHistogramSummary &summary() const { return mSummary; }

  signals:
    //! Emitted on the GUI thread whenever a fresh summary became available.
    void statisticsUpdated();

  private slots:
    void jobFinished();

  private:
    struct JobState
    {
        std::atomic_bool canceled { false };
    };

    void buildGui();
    void populateBandCombo();
    void populateStatsTable();
    void updateStatusLabel();

    QPointer<QgsRasterLayer> mLayer;
    QString mRendererName;
    QgsRasterRendererWidget *mRendererWidget = nullptr;

    QComboBox *mBandCombo = nullptr;
    QComboBox *mBinCountCombo = nullptr;
    QLabel *mStatusLabel = nullptr;
    QTableWidget *mStatsTable = nullptr;
    RsRasterHistogramChart *mChart = nullptr;

    int mBand = 1;
    int mBinCount = 64;

    RsRasterHistogramSummary mSummary;
    std::shared_ptr<JobState> mJob;
    QgsRasterBlockFeedback *mFeedback = nullptr; // owned; deleted only after the worker joined
    std::unique_ptr<QFutureWatcher<RsRasterHistogramSummary>> mWatcher;
};

#endif // RSRASTERHISTOGRAMWIDGET_H
