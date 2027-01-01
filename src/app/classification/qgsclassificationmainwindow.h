#pragma once

#include <QColor>
#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QString>
#include <QVector>

#include <memory>

#include <opencv2/core.hpp>

#include "qgsfeatureid.h"
#include "rs_classifier_backend.h"
#include "rs_classify_session_state.h"
#include "rs_classify_workflow_bridge.h"
#include "rs_classify_workflow_controller.h"
#include "rs_feature_scaler.h"
#include "rs_pixel_ignore_options.h"
#include "rs_post_process_task.h"
#include "shell/gui_job_adapter.h"

#include <functional>

class QCheckBox;
class QCloseEvent;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTimer;

class QgisInterface;
class QAction;
class QDockWidget;
class QgsAdvancedDigitizingDockWidget;
class QgsFeature;
class QgsGeometry;
class QgsLayerTreeView;
class QgsMapCanvas;
class QgsMapLayer;
class QgsMapTool;
class QgsMapToolDigitizeFeature;
class QgsMapToolPan;
class QgsRasterLayer;
class QgsVectorLayer;
class RsRoiCollection;
class RsSessionMapWorkspace;
class RsClassTableWidget;
class RsClassQuickList;
class RsSpectralCurveWidget;
class RsJmMatrixWidget;
class RsRoiToolMagicWand;
class RsRoiToolSamPrompt;
class RsAccuracyPanel;
class RsClassifierSetupBar;
class RsClassifyStepperBar;
class RsClassifyStepHost;
class RsClassifyFlowchartWidget;
class QgsTask;

namespace sicnu
{
  struct AlgorithmTaskInfo;
  namespace data
  {
    class DataManager;
  }
}

/**
 * \brief Pixel-based supervised classification window.
 *
 * Training samples use a standard QGIS memory vector layer + digitizing
 * tools (add polygon / select / delete / edit toggle), rendered with a
 * categorized style by class id — same interaction model as main-window
 * vector editing.
 */
class QgsClassificationMainWindow : public QMainWindow
{
    Q_OBJECT

  public:
    explicit QgsClassificationMainWindow( QgisInterface *iface, QWidget *parent = nullptr );
    ~QgsClassificationMainWindow() override;

    /// Session map workspace (store + tree + optional local bridge). Wave E host.
    RsSessionMapWorkspace *sessionMap() const { return m_sessionMap; }

    /// Inject the shell Data Manager (nullptr-safe). When set, merged-class
    /// outputs are registered as Data Assets in addition to the session layer.
    void setDataManager( sicnu::data::DataManager *dm ) { m_dataManager = dm; }

    /// Workbench 5.0 session contract (H): lifecycle probes on the shared
    /// InteractiveSession surface. Read-only — state stays owned by mSession.
    bool isSessionDirty() const { return mSession.isDirty(); }
    /// True while a TaskCenter-tracked train/classify/CV task is in flight.
    bool hasInFlightCompute() const { return m_classifyBusy || m_jobHandle.isRunning(); }
    /// Cancel the in-flight TaskCenter task through the window's job handle.
    void cancelInFlightCompute() { m_jobHandle.cancel(); }

  public slots:
    bool openSourceRaster();
    bool openSourceRaster( const QString &path );
    void applyClassification();
    void applyPreview();
    void runCrossValidation();
    long startPostProcessTask( const RsPostProcessConfig &cfg,
                               bool loadToLayers,
                               const QString &jobTitle,
                               const QString &algorithmId );
    long startCrossValidationTask( const cv::Mat &X,
                                   const cv::Mat &y,
                                   std::function<std::unique_ptr<RsClassifierBackend>()> factory );
    void recomputeSpectralCurves();
    void recomputeJmMatrix();
    void exportRois();
    void loadRois();
    void loadClassifierModel();
    bool saveClassificationProject( QString path = QString() );
    bool loadProjectFromFile( QString path = QString() );
    /// Export one file through the staged-atomic copy dialog (#1792).
    /// Public for offscreen tests (QFileDialog is driven by a timed
    /// dismisser, same pattern as the shell lifecycle suite).
    bool copyPathWithDialog( const QString &srcPath, const QString &title );
    /// The dialog-free core of copyPathWithDialog (#1792): refuses
    /// dest==src (canonical compare) and publishes staged-atomically.
    /// Deterministic seam the tests drive directly.
    bool copyPathTo( const QString &srcPath, const QString &dest );

    /// Inserts feature geometry into the training sample layer and optionally
    /// reports the new feature id / pixel count. Returns false when insertion fails.
    bool insertSampleGeometry( const QgsFeature &feature,
                               QgsFeatureId *outId = nullptr,
                               qint64 *outPixelCount = nullptr );

  signals:
    void requestLoadToMainMap( const QString &rasterPath );

  protected:
    void closeEvent( QCloseEvent *e ) override;

  private:
    bool m_trainSampleRole = true;
    bool m_classifyBusy = false;
    sicnu::app::GuiJobHandle m_jobHandle{ this };

    void setupMenus();
    void setupToolbars();
    void setupDocks();
    void setupLayerManager();
    void setupStatusBar();
    void setupSampleVectorEditing();
    void setupClassifierBar();
    void setupWorkflowUi();
    void populateStepPanels();
    void refreshWorkflowUi();
    void syncWorkflowFromRois();
    void ensureDefaultClasses();
    void setActiveSampleRole( bool trainRole );
    void setClassifyBusy( bool busy );
    bool buildTrainingData( const QVector<int> &bands,
                            cv::Mat &X,
                            cv::Mat &y,
                            std::vector<int> *groupIds = nullptr,
                            /// Extraction failure detail (e.g. band out of
                            /// range) so callers can surface the real cause
                            /// instead of a generic "not enough samples".
                            QString *errorMessage = nullptr ) const;
    RsPixelIgnoreOptions currentIgnoreOptions() const;
    /// Open one post-process algorithm dialog (Sieve / Majority / …).
    void openPostProcessDialog( int algorithm /* RsPostProcessDialog::Algorithm */ );
    /// Run post-process; \a loadToLayers defaults to adding result to session tree.
    void runPostProcess( const RsPostProcessConfig &cfg,
                         bool loadToLayers = true,
                         const QString &jobTitle = QString(),
                         const QString &algorithmId = QString() );
    void exportSelectedStep7();
    void loadClassificationResultToMain();
    /// Register layer in the session map (store + tree; source of truth for canvas).
    void addSessionLayer( QgsMapLayer *layer, bool insertOnTop = true );
    /**
     * Remove tree node and takeMapLayer from the session store.
     * Does **not** delete the layer — caller owns it afterward (delete on
     * replace paths; keep alive for z-order shuffle re-add).
     */
    void removeSessionLayer( QgsMapLayer *layer );
    /**
     * Preview-overwrite discipline (#1389): settle-detach the previous
     * preview layer (removeSessionLayer), delete it, then take ownership of
     * \a layer. Never assign m_previewLayer directly — the previous layer
     * would leak and stay rendered in the session workspace.
     */
    void replacePreviewLayer( QgsRasterLayer *layer );

    RsClassifySessionState::WorkflowSnapshot captureWorkflowSnapshot() const;
    void applyWorkflowSnapshot( const RsClassifySessionState::WorkflowSnapshot &s );
    bool saveRoisToPath( QString path );

    /// Ensure sample memory layer exists (Polygon, cls_id / cls_name).
    void ensureSampleLayer();
    /// Categorized renderer by cls_id using class colors.
    void applySampleLayerRenderer();
    /// Re-apply current class names/colors to the result raster's paletted
    /// renderer (live palette update). No-op if the result layer is absent or
    /// not a paletted raster (e.g. Int32 output without a color table).
    void applyPreviewLayerRenderer();
    /// Persist class definitions alongside \a rasterPath as <name>.class.json.
    /// No-op if the path is empty or there are no class definitions. Failure
    /// is logged, never fatal.
    void writeClassMetadataSidecar( const QString &rasterPath ) const;
    /// Register \a rasterPath as a Data Asset in the shell DataManager when
    /// available. No-op if no DataManager was injected; failure is logged.
    void registerOutputInDataManager( const QString &rasterPath );
    /// Apply a staged class merge to samples and class defs. Returns false
    /// when the sample commit fails; class defs are left unchanged then.
    bool applyPendingClassMerge();
    /// Merge \a sources into \a targetId via an async recode task. The sample
    /// relabel and class-def update run only after that recode succeeds, so a
    /// failed or cancelled recode leaves the table and the samples as they
    /// were. Refuses to start while a classify/post-process job is busy.
    void runMergeClasses( const QList<int> &sources, int targetId,
                          const QString &targetName, const QColor &targetColor );
    /// Enable/disable the merge action based on current row selection count.
    void updateMergeActionEnabled();
    /// Rebuild RsRoiCollection from sample layer features (training cache).
    void rebuildRoisFromSampleLayer();
    /// Push RsRoiCollection geometries into the sample layer (load path).
    /// When \a pixelCounts has one entry per ROI, that streaming burn count
    /// is stored in px_count; otherwise the stored index-list size is used.
    void syncSampleLayerFromRois( const QVector<qint64> &pixelCounts = {} );
    void updateRoiStatusLabels();
    int resolveActiveClassId( int preferred = 0 ) const;
    void ensureSampleLayerEditing( bool on );
    void deleteSelectedSamples();

    QgisInterface *m_iface = nullptr;
    QgsMapCanvas *m_canvas = nullptr;
    RsRoiCollection *m_rois = nullptr;
    sicnu::data::DataManager *m_dataManager = nullptr;

    /// Session-local map stack (store + tree + model + bridge).
    RsSessionMapWorkspace *m_sessionMap = nullptr;
    QgsLayerTreeView *m_layerTreeView = nullptr;
    QDockWidget *m_layerTreeDock = nullptr;

    /// Training sample vector layer (memory, owned via session map store).
    QgsVectorLayer *m_sampleLayer = nullptr;
    QgsAdvancedDigitizingDockWidget *m_cadDock = nullptr;
    QgsMapToolPan *m_toolPan = nullptr;
    QgsMapTool *m_toolSelect = nullptr;
    QgsMapToolDigitizeFeature *m_toolAddPolygon = nullptr;
    /// Optional flood-fill helper that still writes into m_sampleLayer.
    RsRoiToolMagicWand *m_toolMagicWand = nullptr;
    /// Interactive SAM click/box prompt ROI extraction tool.
    RsRoiToolSamPrompt *m_toolSamPrompt = nullptr;
    /// Feature id of the active SAM ROI generation; a roiRevised refinement
    /// replaces this geometry instead of appending a duplicate sample.
    QgsFeatureId m_activeSamFeatureId = -1;
    /// Sample features written by the active SAM generation. Disconnected
    /// components become separate Polygon features; a refinement removes all
    /// of them before writing the replacement.
    QVector<QgsFeatureId> m_activeSamFeatureIds;
    QVector<QgsFeatureId> m_lastInsertedSampleIds;
    QAction *m_toggleEditAction = nullptr;
    QAction *m_addPolygonAction = nullptr;
    QAction *m_deleteSelectedAction = nullptr;
    bool mSuppressSampleSync = false;
    /// A digitize or ROI-reload burn passed the 250000-candidate ceiling.
    /// The stored index list is only a prefix; training must report the
    /// extraction budget error instead of treating that prefix as complete.
    bool m_roiCandidateCapped = false;

    RsClassifyWorkflowController *m_workflow = nullptr;
    std::unique_ptr<RsClassifyWorkflowBridge> m_workflowBridge;
    RsClassifyStepperBar *m_stepper = nullptr;
    RsClassifyStepHost *m_stepHost = nullptr;
    QDockWidget *m_workflowDock = nullptr;
    RsClassifyFlowchartWidget *m_flowchartWidget = nullptr;
    QDockWidget *m_flowchartDock = nullptr;

    QLabel *m_stepClassCountLabel = nullptr;
    QLabel *m_stepSampleStatsLabel = nullptr;
    QPushButton *m_stepTrainRoleBtn = nullptr;
    QPushButton *m_stepValidRoleBtn = nullptr;
    QAction *m_trainRoleAction = nullptr;
    QAction *m_validRoleAction = nullptr;
    QPushButton *m_stepCvBtn = nullptr;
    QPushButton *m_stepPreviewBtn = nullptr;
    QPushButton *m_stepApplyBtn = nullptr;

    RsAccuracyPanel *m_accuracyPanel = nullptr;
    QPushButton *m_stepAccuracyPopupBtn = nullptr;

    QString m_lastClassifyPath;
    QString m_lastPostRasterPath;
    QString m_lastPostVectorPath;
    /// Output path of the in-flight class merge. Set in runMergeClasses and
    /// cleared when another post-process starts or the merge task settles.
    /// Gates DataManager registration and the deferred class-table update so
    /// only a successful merge (not sieve/majority/clump) rewrites classes.
    QString m_lastMergeOutputPath;
    /// Sample relabel + class-def edit held until the merge recode succeeds.
    /// Cleared without applying when that recode fails or is cancelled.
    struct PendingClassMerge
    {
      bool active = false;
      QList<int> sources;
      int targetId = 0;
      QString targetName;
      QColor targetColor;
    };
    PendingClassMerge m_pendingClassMerge;

    QCheckBox *m_exportClassifiedCb = nullptr;
    QCheckBox *m_exportPostRasterCb = nullptr;
    QCheckBox *m_exportPostVectorCb = nullptr;
    QCheckBox *m_exportRoiCb = nullptr;
    QCheckBox *m_exportAccuracyCsvCb = nullptr;
    QCheckBox *m_exportProjectCb = nullptr;
    QPushButton *m_exportSelectedBtn = nullptr;
    QPushButton *m_exportLoadToMainBtn = nullptr;

    QString m_accuracySource;
    QString m_projectPath;

    QDockWidget *m_classListDock = nullptr;
    QDockWidget *m_classQuickListDock = nullptr;
    QDockWidget *m_jmDock = nullptr;
    QDockWidget *m_spectralDock = nullptr;

    RsClassTableWidget *m_classTableWidget = nullptr;
    QAction *m_mergeClassesAction = nullptr;
    RsClassQuickList *m_classQuickListWidget = nullptr;
    RsSpectralCurveWidget *m_spectralCurve = nullptr;
    RsJmMatrixWidget *m_jmMatrix = nullptr;

    QString m_sourceRasterPath;
    int m_sourceWidth = 0;
    int m_sourceHeight = 0;
    int m_sourceBandCount = 0;
    double m_sourceGt[6] = { 0, 1, 0, 0, 0, -1 };

    RsClassifierSetupBar *m_classifierBar = nullptr;
    QAction *m_applyAction = nullptr;
    QAction *m_openRasterAction = nullptr;
    QgsRasterLayer *m_sourceLayer = nullptr;
    QgsRasterLayer *m_previewLayer = nullptr;

    QTimer *m_jmRecomputeTimer = nullptr;
    QTimer *m_spectralCurveTimer = nullptr;

    /// Async spectral-curve recompute state (#1794): every recompute bump
    /// supersedes in-flight work; a stale landing is dropped.
    quint64 m_spectralRecomputeEpoch = 0;
    /// RsScanPool generation of the in-flight recompute (0 = none);
    /// cancelled at window destruction so a dying studio stops the read.
    quint64 m_spectralRecomputeScan = 0;

    std::unique_ptr<RsClassifierBackend> m_loadedBackend;
    RsFeatureScaler m_loadedScaler;
    QString m_loadedModelPath;

    RsClassifySessionState mSession;
    bool mSuppressDirty = false;
    QString mLastModelPath;

  private slots:
    void onSampleDigitized( const QgsFeature &feature );
    void onMagicWandRoi( const QgsGeometry &geom, int classId );
    void onSamRoiRevised( const QgsGeometry &geom, int classId );
    void onCurrentClassChanged( int classId );
    void onSampleLayerEdited();
    void onToggleEditing( bool on );
    void onMergeClassesRequested( const QList<int> &sourceClassIds, int targetClassId,
                                  const QString &targetName, const QColor &targetColor );
};
