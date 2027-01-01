// main_window_processing.cpp — RS processing dialog slots
// Extracted from main_window.cpp for maintainability
//
// Migration note (W1–W5): high-frequency RS tools prefer WorkflowRuntime via
// openWorkflowTool(definitionId) when m_sessionController is available.
// Legacy QDialog paths remain as fallback (no session controller / headless
// callers) and for tools not yet registered as atomic definitions.
#include "main_window.h"

#include "project_context.h"

#include <QPointer>

#include <memory>

#include "dialogs/image_enhancement_panel.h"
#include "dialogs/band_math_dialog.h"
#include "dialogs/spectral_index_dialog.h"
#include "dialogs/atmospheric_dialog.h"
#include "dialogs/qa_mask_dialog.h"
#include "dialogs/apply_mask_dialog.h"
#include "dialogs/spectral_library_dialog.h"
#include "dialogs/post_classification_dialog.h"
#include "widgets/spectral_profile_widget.h"
#include "map_tools/rs_roi_spectrum_tool.h"
#include "dialogs/radiometric_calibration_dialog.h"
#include "dialogs/orthorectification_dialog.h"
#include "dialogs/contrast_stretch_dialog.h"
#include "dialogs/spatial_filter_dialog.h"
#include "dialogs/speckle_filter_dialog.h"
#include "dialogs/pca_dialog.h"
#include "dialogs/band_ratio_dialog.h"
#include "dialogs/terrain_dialog.h"
#include "dialogs/fusion_dialog.h"
#include "dialogs/mosaic_dialog.h"
#include "dialogs/temporal_analysis_dialog.h"
#include "dialogs/change_detection_dialog.h"
#include "dialogs/crs_preset_dialog.h"
#include "dialogs/comparison_dialog.h"
#include "dialogs/batch_processing_dialog.h"
#include "dialogs/sicnu_algorithm_dialog.h"
#include "map_tools/swipe_map_tool.h"
#include "widgets/histogram_stretch_widget.h"

#include <qgsapplication.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>
#include <qgsdockwidget.h>
#include <QMessageBox>
#include <QStatusBar>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>
#include <qgsmapcanvas.h>
#include <processing/qgsprocessingregistry.h>

#include <QMessageBox>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QStatusBar>

// ---------------------------------------------------------------------------
// Helper: find active/selected raster layer (no project-wide fallback)
// ---------------------------------------------------------------------------

static QgsRasterLayer *findActiveRaster(QgisDesktopWindow *win)
{
    // Try active layer first
    QgsRasterLayer *rl = qobject_cast<QgsRasterLayer*>(win->activeLayer());
    if (rl) return rl;

    // Try selected layers
    for (QgsMapLayer *layer : win->selectedLayers()) {
        if (layer->type() == Qgis::LayerType::Raster)
            return qobject_cast<QgsRasterLayer*>(layer);
    }

    return nullptr;
}

// Helper: find raster layer with project-wide fallback (for legacy dialogs)
// ---------------------------------------------------------------------------

static QgsRasterLayer *findAnyRaster(QgisDesktopWindow *win)
{
    QgsRasterLayer *rl = findActiveRaster(win);
    if (rl) return rl;

    // Fallback: first raster layer in project
    for (QgsMapLayer *layer : QgsProject::instance()->mapLayers().values()) {
        if (layer->type() == Qgis::LayerType::Raster)
            return qobject_cast<QgsRasterLayer*>(layer);
    }

    return nullptr;
}

// ---------------------------------------------------------------------------
// Helper: open a raster processing dialog and load result
// ---------------------------------------------------------------------------

template<typename DialogType>
static void openRasterDialog(QgisDesktopWindow *win, const QString &title,
                             QgsRasterLayer *rasterLayer = nullptr)
{
    DialogType dialog(win);
    if (rasterLayer) {
        dialog.setRasterLayer(rasterLayer);
    }
    // Review dialogs (shouldAutoAcceptOnSuccess()==false) stay open after
    // completion and own the single result load themselves (#674 review):
    // the TaskCenter auto-load is disabled for this seam.
    QObject::connect(&dialog, &RasterProcessingDialogBase::resultReadyForDisplay,
                     win, &QgisDesktopWindow::loadRasterLayer);
    if (dialog.exec() == QDialog::Accepted) {
        QString outPath = dialog.outputPath();
        if (!outPath.isEmpty() && QFile::exists(outPath))
            win->loadRasterLayer(outPath);
    }
}

// ---------------------------------------------------------------------------
// Processing algorithm dialog (from Processing Toolbox)
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openProcessingAlgorithm(const QString &algorithmId)
{
    const QgsProcessingAlgorithm *alg = QgsApplication::processingRegistry()->algorithmById(algorithmId);
    if (!alg)
    {
        QMessageBox::warning(this, tr("Algorithm Not Found"),
                             tr("Could not find processing algorithm: %1").arg(algorithmId));
        return;
    }

    std::unique_ptr<QgsProcessingAlgorithm> algorithm(alg->create());
    if (!algorithm)
        return;

    auto *dlg = new SicnuAlgorithmDialog(this);
    dlg->setAlgorithm(algorithm.release());
    dlg->buildParameterWidgets();
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->show();
}

// ---------------------------------------------------------------------------
// Image Enhancement Panel
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openImageEnhancementPanel()
{
    QgsRasterLayer *rasterLayer = findAnyRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("Image Enhancement"),
                                 tr("Please select a raster layer first."));
        return;
    }
    // Modeless: exec() kept the main window frozen until the task finished.
    // Nothing after exec() used the dialog; DeleteOnClose frees it.
    auto *dialog = new ImageEnhancementPanel(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setRasterLayer(rasterLayer);
    dialog->show();
}

// ---------------------------------------------------------------------------
// Band Math dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openBandMathDialog()
{
    if ( m_sessionController )
    {
        openWorkflowTool( QStringLiteral( "tool.rs.band_math" ) );
        return;
    }
    QgsRasterLayer *rasterLayer = findAnyRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("Band Math"),
                                 tr("Please select a raster layer first."));
        return;
    }
    openRasterDialog<BandMathDialog>(this, tr("Band Math"), rasterLayer);
}

// ---------------------------------------------------------------------------
// Spectral Index dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openSpectralIndexDialog()
{
    if ( m_sessionController )
    {
        openWorkflowTool( QStringLiteral( "tool.rs.spectral_index" ) );
        return;
    }
    QgsRasterLayer *rasterLayer = findAnyRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("Spectral Index"),
                                 tr("Please select a raster layer first."));
        return;
    }

    SpectralIndexDialog dialog(this);
    dialog.setRasterLayer(rasterLayer);
    // Let the user pick a registered Data Asset as input and commit the output
    // transactionally, when a Data Manager is available.
    if (m_projectContext)
        dialog.setDataManager(&m_projectContext->dataManager());
    if (dialog.exec() == QDialog::Accepted) {
        QString outPath = dialog.outputPath();
        if (!outPath.isEmpty() && QFile::exists(outPath))
            loadRasterLayer(outPath);
    }
}

// ---------------------------------------------------------------------------
// Atmospheric Correction dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openAtmosphericCorrectionDialog()
{
    if ( m_sessionController )
    {
        openWorkflowTool( QStringLiteral( "tool.rs.atmospheric_correction" ) );
        return;
    }
    QgsRasterLayer *rasterLayer = findAnyRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("Atmospheric Correction"),
                                 tr("Please select a raster layer first."));
        return;
    }
    openRasterDialog<AtmosphericDialog>(this, tr("Atmospheric Correction"), rasterLayer);
}

// ---------------------------------------------------------------------------
// Radiometric calibration dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openRadiometricCalibrationDialog()
{
    QgsRasterLayer *rasterLayer = findAnyRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("Radiometric Calibration"),
                                 tr("Select a raster layer first."));
        return;
    }
    openRasterDialog<RadiometricCalibrationDialog>(this, tr("Radiometric Calibration"), rasterLayer);
}

// ---------------------------------------------------------------------------
// Orthorectification dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openOrthorectificationDialog()
{
    QgsRasterLayer *rasterLayer = findAnyRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("Orthorectification"),
                                 tr("Select a raster layer first."));
        return;
    }
    openRasterDialog<OrthorectificationDialog>(this, tr("Orthorectification"), rasterLayer);
}

// ---------------------------------------------------------------------------
// QA Mask dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openQaMaskDialog()
{
    QgsRasterLayer *rasterLayer = findAnyRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("QA Mask"),
                                 tr("Select a raster layer first."));
        return;
    }
    openRasterDialog<QaMaskDialog>(this, tr("QA Mask"), rasterLayer);
}

void QgisDesktopWindow::openApplyMaskDialog()
{
    QgsRasterLayer *rasterLayer = findAnyRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("Apply Mask"),
                                 tr("Select a raster layer first."));
        return;
    }
    ApplyMaskDialog dlg(this);
    dlg.setRasterLayer(rasterLayer);
    dlg.exec();
}

void QgisDesktopWindow::openPostClassificationDialog()
{
    QgsRasterLayer *rasterLayer = findAnyRaster(this);
    if (!rasterLayer)
    {
        QMessageBox::information(this, tr("Post-Classification Comparison"),
                                 tr("Select a raster layer first."));
        return;
    }
    PostClassificationDialog dlg(this);
    dlg.populateLayers();
    // Never loads on accept (#674 review): the dialog's own signal is the
    // single load path for its result.
    QObject::connect(&dlg, &RasterProcessingDialogBase::resultReadyForDisplay,
                     this, &QgisDesktopWindow::loadRasterLayer);
    dlg.exec();
}

void QgisDesktopWindow::openSpectralLibraryDialog()
{
    SpectralLibraryDialog dlg(this);
    if (m_spectralProfile && m_spectralProfile->hasData())
    {
        dlg.setSpectrum(m_spectralProfile->values(),
                        m_spectralProfile->wavelengths(),
                        m_spectralProfile->bandLabels(),
                        m_spectralProfile->fwhm());
    }
    dlg.exec();
}

void QgisDesktopWindow::activateRoiSpectrumTool()
{
    QgsRasterLayer *rasterLayer = findActiveRaster(this);
    if (!rasterLayer)
    {
        QMessageBox::information(this, tr("ROI Mean Spectrum"),
                                 tr("Select a raster layer first."));
        return;
    }
    if (!m_mapCanvas || !m_identifyTool)
        return;

    // Re-invocation replaces the previous tool: an abandoned polygon would
    // otherwise keep a canvas-child tool (and its rubber band) alive behind
    // the new reference. Unset it from the canvas first so ~QgsMapTool does
    // not deactivate a half-destroyed object.
    if ( m_roiSpectrumTool )
    {
        RsRoiSpectrumTool *abandoned = m_roiSpectrumTool;
        m_roiSpectrumTool = nullptr;
        if ( m_mapCanvas && m_mapCanvas->mapTool() == abandoned )
            m_mapCanvas->unsetMapTool( abandoned );
        // #1745: unsetMapTool deactivates the tool, and deactivate()
        // deleteLater()s an unfinished polygon's tool. A sync delete of the
        // same object would race that deferred release — release ownership
        // exactly once, always deferred: deleteLater is idempotent (Qt frees
        // the object a single time even when scheduled repeatedly).
        abandoned->deleteLater();
    }

    // The tool computes the ROI mean spectrum and reports it into the Spectral
    // Profile dock; afterwards the canvas returns to the identify tool. The
    // callback is the tool's sole owner — it always restores the tool and
    // releases (empty values carry an error message in layerName).
    // selfGuard breaks the constructor self-reference: the lambda outlives
    // its own creation statement, so the QPointer is filled right after the
    // tool exists and stays alive exactly as long as the callback does.
    auto selfGuard = std::make_shared<QPointer<RsRoiSpectrumTool>>();
    auto *roiTool = new RsRoiSpectrumTool(
      m_mapCanvas, rasterLayer,
      [this, selfGuard](const QVector<double> &values, const QVector<double> &wavelengths,
                        const QVector<QString> &labels, const QString &layerName)
      {
        if (!values.isEmpty() && m_spectralProfile)
        {
          m_spectralProfile->setSpectrum(values, wavelengths, labels, layerName);
        }
        else if (!layerName.isEmpty() && statusBar())
        {
          statusBar()->showMessage(layerName, 4000);
        }
        if (m_mapCanvas && m_identifyTool)
          m_mapCanvas->setMapTool(m_identifyTool);
        // Safe asynchronous deletion — but ONLY of the tool this callback
        // belongs to (R1 S3): a re-invoke between this watcher's firing and
        // the deferred delete must not silently release the NEW tool.
        QPointer<RsRoiSpectrumTool> me = *selfGuard;
        if (me)
          me->deleteLater(); // the firing tool itself (alive right now)
      });
    *selfGuard = roiTool;
    m_roiSpectrumTool = roiTool;

    m_mapCanvas->setMapTool(m_roiSpectrumTool.data());
}

// ---------------------------------------------------------------------------
// Contrast Stretch dialog (processing — writes a new GeoTIFF)
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openContrastStretchDialog()
{
    QgsRasterLayer *rasterLayer = findActiveRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("Contrast Stretch"),
                                 tr("Please select a raster layer first."));
        return;
    }
    openRasterDialog<ContrastStretchDialog>(this, tr("Contrast Stretch"), rasterLayer);
}

// ---------------------------------------------------------------------------
// Display stretch panel (renderer only — same idea as layer properties symbology)
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openDisplayStretchPanel()
{
    QgsRasterLayer *rasterLayer = findActiveRaster( this );
    if ( !rasterLayer )
        rasterLayer = findAnyRaster( this );
    if ( !rasterLayer )
    {
        QMessageBox::information( this, tr( "Display Stretch" ),
                                  tr( "Select or load a raster layer first.\n"
                                      "This feature only adjusts the map display contrast; it exports no new file." ) );
        return;
    }

    if ( !m_histogramStretchDock || !m_histogramStretch )
    {
        QMessageBox::warning( this, tr( "Display Stretch" ),
                              tr( "The display stretch panel has not been initialized." ) );
        return;
    }

    m_histogramStretch->setRasterLayer( rasterLayer );
    m_histogramStretchDock->setWindowTitle(
      tr( "Display Stretch — %1" ).arg( rasterLayer->name() ) );
    m_histogramStretchDock->show();
    m_histogramStretchDock->raise();
    statusBar()->showMessage(
      tr( "Display stretch: modifies the layer renderer only; affects display and writes no new raster." ), 5000 );
}

// ---------------------------------------------------------------------------
// Spatial Filter dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openSpatialFilterDialog()
{
    QgsRasterLayer *rasterLayer = findActiveRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("Spatial Filter"),
                                 tr("Please select a raster layer first."));
        return;
    }
    openRasterDialog<SpatialFilterDialog>(this, tr("Spatial Filter"), rasterLayer);
}

// ---------------------------------------------------------------------------
// Speckle Filter (SAR) dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openSpeckleFilterDialog()
{
    QgsRasterLayer *rasterLayer = findActiveRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("Speckle Filter"),
                                 tr("Please select a raster layer first."));
        return;
    }
    openRasterDialog<SpeckleFilterDialog>(this, tr("Speckle Filter"), rasterLayer);
}

// ---------------------------------------------------------------------------
// PCA dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openPcaDialog()
{
    if ( m_sessionController )
    {
        openWorkflowTool( QStringLiteral( "tool.rs.pca" ) );
        return;
    }
    QgsRasterLayer *rasterLayer = findActiveRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("PCA"),
                                 tr("Please select a raster layer first."));
        return;
    }
    openRasterDialog<PcaDialog>(this, tr("PCA"), rasterLayer);
}

// ---------------------------------------------------------------------------
// Band Ratio / IHS dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openBandRatioDialog()
{
    QgsRasterLayer *rasterLayer = findActiveRaster(this);
    if (!rasterLayer) {
        QMessageBox::information(this, tr("Band Ratio / IHS"),
                                 tr("Please select a raster layer first."));
        return;
    }
    openRasterDialog<BandRatioDialog>(this, tr("Band Ratio / IHS"), rasterLayer);
}

// ---------------------------------------------------------------------------
// Terrain Analysis dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openTerrainDialog()
{
    if ( m_sessionController )
    {
        openWorkflowTool( QStringLiteral( "tool.rs.terrain_analysis" ) );
        return;
    }
    openRasterDialog<TerrainDialog>(this, tr("Terrain Analysis"));
}

// ---------------------------------------------------------------------------
// Image Fusion dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openFusionDialog()
{
    if ( m_sessionController )
    {
        openWorkflowTool( QStringLiteral( "tool.rs.image_fusion" ) );
        return;
    }
    openRasterDialog<FusionDialog>(this, tr("Image Fusion"));
}

// ---------------------------------------------------------------------------
// Mosaic dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openMosaicDialog()
{
    if ( m_sessionController )
    {
        openWorkflowTool( QStringLiteral( "tool.rs.mosaic" ) );
        return;
    }
    openRasterDialog<MosaicDialog>(this, tr("Mosaic"));
}

// ---------------------------------------------------------------------------
// Temporal Analysis dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openTemporalAnalysisDialog()
{
    auto *dialog = new TemporalAnalysisDialog(this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    if (m_projectContext)
        dialog->setDataManager(&m_projectContext->dataManager());
    // The post-exec load moves onto finished so the dialog can be modeless.
    // QPointer: a destroyed dialog must not be asked for its outputs.
    const QPointer<TemporalAnalysisDialog> guard(dialog);
    connect(dialog, &QDialog::finished, this, [this, guard](int result) {
        if (!guard)
            return;
        if (result != QDialog::Accepted || !guard->wantsRasterLoad())
            return;
        // Load every produced raster: grouped composite runs write one file
        // per period, and the bare output path alone would load nothing
        // (#719). Falls back to the requested path for operators whose result
        // payload was not captured.
        QStringList outputs = guard->producedOutputs();
        if (outputs.isEmpty())
            outputs.append(guard->outputPath());
        for (const QString &outPath : outputs)
        {
            if (!outPath.isEmpty() && QFile::exists(outPath))
                loadRasterLayer(outPath);
        }
    });
    dialog->show();
}

// ---------------------------------------------------------------------------
// Change Detection dialog
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openChangeDetectionDialog()
{
    if ( m_sessionController )
    {
        openWorkflowTool( QStringLiteral( "tool.rs.change_detection" ) );
        return;
    }
    ChangeDetectionDialog dialog(this);
    dialog.populateLayers();
    // ChangeDetectionDialog keeps its result summary open instead of
    // auto-accepting; the base dialog emits the completed output exactly once
    // for the shell to display.
    QObject::connect(&dialog, &RasterProcessingDialogBase::resultReadyForDisplay,
                     this, &QgisDesktopWindow::loadRasterLayer);
    if (dialog.exec() == QDialog::Accepted) {
        QString outPath = dialog.outputPath();
        if (!outPath.isEmpty() && QFile::exists(outPath))
            loadRasterLayer(outPath);
    }
}

// ---------------------------------------------------------------------------
// CRS Preset dialog (project CRS)
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openCrsPresetDialog()
{
    CrsPresetDialog dlg( this );
    if ( dlg.exec() == QDialog::Accepted )
    {
        int epsg = dlg.selectedEpsg();
        if ( epsg > 0 )
        {
            QgsCoordinateReferenceSystem crs = QgsCoordinateReferenceSystem::fromEpsgId( epsg );
            if ( crs.isValid() )
            {
                QgsProject::instance()->setCrs( crs );
                m_mapCanvas->setDestinationCrs( crs );
                m_mapCanvas->refresh();
                updateCrsDisplay();
                statusBar()->showMessage( tr( "Project CRS set to: %1" ).arg( crs.authid() ), 3000 );
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Set Layer CRS from Preset
// ---------------------------------------------------------------------------

void QgisDesktopWindow::setLayerCrsFromPreset()
{
    QList<QgsMapLayer *> selected = selectedLayers();
    if ( selected.isEmpty() )
    {
        QMessageBox::information( this, tr( "Set Layer CRS" ), tr( "No layer selected." ) );
        return;
    }

    QgsMapLayer *layer = selected.first();

    CrsPresetDialog dlg( this );
    if ( dlg.exec() == QDialog::Accepted )
    {
        int epsg = dlg.selectedEpsg();
        if ( epsg > 0 )
        {
            QgsCoordinateReferenceSystem crs = QgsCoordinateReferenceSystem::fromEpsgId( epsg );
            if ( crs.isValid() )
            {
                layer->setCrs( crs );
                m_mapCanvas->refresh();
                statusBar()->showMessage(
                    tr( "Layer CRS set to: %1 for \"%2\"" ).arg( crs.authid(), layer->name() ), 3000 );
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Comparison dialog (View > Compare Layers)
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openComparisonDialog()
{
    ComparisonDialog dialog(this);
    dialog.exec();
}

// ---------------------------------------------------------------------------
// Swipe comparison tool (View > Swipe Layers)
// ---------------------------------------------------------------------------

void QgisDesktopWindow::toggleSwipeTool()
{
    if (!m_mapCanvas)
        return;

    if (m_mapCanvas->mapTool() == m_swipeTool) {
        // Deactivate: restore pan tool
        m_mapCanvas->setMapTool(m_panTool);
        statusBar()->showMessage(tr("Swipe tool deactivated"), 2000);
        return;
    }

    // Lazily create the swipe tool. Parented to the canvas: QgsMapTool is
    // NOT owned by the canvas that uses it and this member is a raw
    // pointer — without the parent every MainWindow leaked the tool (#1389).
    if (!m_swipeTool) {
        m_swipeTool = new SwipeMapTool(m_mapCanvas);
        m_swipeTool->setParent(m_mapCanvas);
    }

    // Use current layer as base and first other visible raster as compare.
    // "Two rasters" is only the right explanation when the canvas really
    // has fewer than two; a non-raster current layer is a different failure.
    QgsMapLayer *baseLayer = m_mapCanvas->currentLayer();
    QgsMapLayer *compareLayer = nullptr;
    int rasterCount = 0;

    const auto layers = m_mapCanvas->layers();
    for (QgsMapLayer *layer : layers) {
        if (!layer || layer->type() != Qgis::LayerType::Raster)
            continue;
        ++rasterCount;
        if (layer != baseLayer && !compareLayer)
            compareLayer = layer;
    }

    if (rasterCount < 2) {
        statusBar()->showMessage(tr("Swipe requires at least two raster layers"), 3000);
        return;
    }
    if (!baseLayer || baseLayer->type() != Qgis::LayerType::Raster || !compareLayer) {
        statusBar()->showMessage(tr("Swipe requires the current layer to be a raster"), 3000);
        return;
    }

    m_swipeTool->setBaseLayer(baseLayer);
    m_swipeTool->setCompareLayer(compareLayer);
    m_mapCanvas->setMapTool(m_swipeTool);
    statusBar()->showMessage(tr("Swipe tool active — move mouse to compare '%1' vs '%2'")
                                 .arg(baseLayer->name(), compareLayer->name()), 3000);
}

// ---------------------------------------------------------------------------
// Batch processing dialog (Processing > Batch Processing)
// ---------------------------------------------------------------------------

void QgisDesktopWindow::openBatchProcessingDialog()
{
    BatchProcessingDialog dialog(this);
    dialog.exec();
}
