// src/app/dialogs/comparison_dialog.h
#pragma once

#include <QDialog>
#include <QPointer>

class ComparisonWidget;
class QComboBox;
class QPushButton;
class RasterLayerCombo;
class QgsRasterLayer;
class QgsMapRendererParallelJob;

/**
 * Dialog for comparing two raster layers side-by-side or with flicker mode.
 */
class ComparisonDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ComparisonDialog(QWidget *parent = nullptr);
    ~ComparisonDialog() override;

    void setLeftLayer(QgsRasterLayer *layer);
    void setRightLayer(QgsRasterLayer *layer);

private slots:
    void onBrowseLeft();
    void onBrowseRight();
    void onLoadLayers();

private:
    void setupUi();
    void loadLayerToWidget(QgsRasterLayer *layer, bool isLeft);

    ComparisonWidget *m_comparisonWidget = nullptr;
    RasterLayerCombo *m_leftLayerCombo = nullptr;
    RasterLayerCombo *m_rightLayerCombo = nullptr;
    QPushButton *m_loadButton = nullptr;

    // #2316: borrowed project layers — QPointer self-nulls when a queued
    // removal fires inside exec()'s event loop; the watchRenderLayer
    // tripwire below settles the render jobs, these guard every other use.
    QPointer<QgsRasterLayer> m_leftLayer;
    QPointer<QgsRasterLayer> m_rightLayer;

    // Asynchronous preview renders (#634): waitForFinished() on the GUI
    // thread blocked until both 400x400 renders completed - on /vsicurl/
    // or overview-less sources that froze the dialog. One job per side,
    // result delivered via the finished signal (SwipeMapTool pattern).
    QgsMapRendererParallelJob *m_leftJob = nullptr;
    QgsMapRendererParallelJob *m_rightJob = nullptr;

    // Deletion tripwires for the BORROWED project layers baked into the
    // preview jobs' QgsMapSettings (#1389 follow-up): the dialog is modal,
    // but queued layer removals can still fire inside exec()'s event loop —
    // willBeDeleted settles the affected preview render first.
    QMetaObject::Connection m_leftDeletionConn;
    QMetaObject::Connection m_rightDeletionConn;

    void startPreviewRender(QgsRasterLayer *layer, bool isLeft);
    void watchRenderLayer(QgsRasterLayer *layer, bool isLeft);
    //! Blocking-cancel both preview jobs (the ~ComparisonDialog idiom).
    void settlePreviewJobs();
};
