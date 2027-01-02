// rs_obia_main_window.h — OBIA window (flat + hierarchical), operator client (#663).
//
// Thin client over the rs:obia_* operator seam: every processing flow
// (segmentation, feature extraction, ROI labeling, flat/hierarchy
// classification, vector export) is submitted to the Task Center as a real
// operator id. In-memory state (segment map, stats, labels, hierarchy) is
// presentation cache rehydrated from operator file outputs. The one
// documented exception is the interactive hierarchy-consolidation on label
// maps (RsHierarchyClassConsolidator — no operator yet, ADR 0126 debt).
#pragma once

#include <QMainWindow>

#include "rs_object_hierarchy.h"
#include "rs_segment_map.h"
#include "rs_segment_features.h"
#include "rs_segment_info_dock.h"
#include "rs_segment_select_tool.h"
#include "rs_obia_operator_adapter.h"
#include "rs_accuracy_assessment.h"

#include "processing/framework/task_center.h"

#include <qgsmapcanvas.h>
#include <qgsrasterlayer.h>

#include <QDockWidget>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QTableView>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QToolBar>
#include <QFutureWatcher>

#include <memory>

class QgsLayerTree;
class QgsLayerTreeModel;
class QgsLayerTreeView;
class QProgressDialog;
class RsSessionMapWorkspace;

class RsObiaMainWindow : public QMainWindow
{
    Q_OBJECT
  public:
    explicit RsObiaMainWindow( QWidget *parent = nullptr );
    ~RsObiaMainWindow() override;

    /// Session map stack (Wave E secondary Display View host).
    RsSessionMapWorkspace *sessionMap() const { return m_sessionMap; }

    /// Segmentation options collected from the toolbar (schema defaults).
    using SegmentOptions = RsObiaOperatorAdapter::SegmentOptions;

    /// Flat segmentation via the rs:obia_segment operator. Returns the task
    /// id, or -1 if busy. Feature extraction chains automatically.
    long startSegmentationTask( const SegmentOptions &opts );

    /// Two-level hierarchy via rs:obia_hierarchy. Returns the task id, or -1
    /// if busy / no raster. Feature extraction chains automatically off the
    /// fine labels raster once the build completes.
    long startHierarchyTask( int spatialRadius, double rangeRadius, int minRegionSize,
                             double watershedThreshold = 0.01 );

    /// Object-feature extraction via rs:obia_features. `level < 0` uses the
    /// flat segmentation labels. When `afterHierarchyBuild` is true, labels
    /// come from the pending hierarchy fine raster even before the hierarchy
    /// has been applied to the window. Returns the task id, or -1.
    long startFeaturesTask( int level, bool afterHierarchyBuild );

    /// Load a raster into the session canvas (test-friendly path behind the
    /// Load Raster file dialog).
    bool loadRasterFile( const QString &path );

    enum class PendingOp
    {
      None,
      Segmentation,       // rs:obia_segment in flight
      SegmentFeatures,    // chained rs:obia_features after segmentation
      Hierarchy,          // rs:obia_hierarchy build in flight
      HierarchyFeatures,  // chained / on-demand rs:obia_features (level L)
      HierarchyClassify,  // rs:obia_hierarchy classify leg
      FlatClassify,       // rs:obia_classify
      LabelImport,        // rs:obia_label
      Export,             // gdal:polygonize
    };

    // #2818: busy covers the whole asynchronous pipeline — the TaskCenter
    // task AND the pool-thread rehydration that follows it. Task completion
    // clears m_pendingTaskId while fromGeoTIFF/CSV parsing is still running;
    // admitting a new task in that window reuses the scratch files the old
    // worker is reading.
    bool isBusy() const;
    long pendingTaskId() const { return m_pendingTaskId; }
    PendingOp pendingOp() const { return m_pendingOp; }
    void cancelActiveTask();

    int segmentCount() const { return static_cast<int>( mSegMap.segmentCount() ); }

    /// Last classification output path (empty if none).
    QString lastClassRasterPath() const { return mLastClassRasterPath; }
    bool hasAccuracyResult() const { return mHasAccuracy; }
    RsAccuracyAssessment::Result lastAccuracy() const { return mLastAccuracy; }

  signals:
    /// Ask main window to load the classified raster into the project canvas.
    void requestLoadToMainMap( const QString &rasterPath );
    /// Classification finished with optional training-set accuracy.
    void classificationFinished( const QString &rasterPath,
                                 const RsAccuracyAssessment::Result &accuracy );

  private slots:
    void loadRaster();
    void runSegmentation();
    void runHierarchicalSegmentation();
    void runClassification();
    void exportResult();
    void importRoiLabels();
    void onActiveLevelChanged( int level );
    void onClassifyLevelChanged( int level );

    void onSegmentSelected( quint32 segmentId );
    void onSelectionCleared();
    void onAssignClass();
    void onClassTableContextMenu( const QPoint &pos );
    void onSegmentTableContextMenu( const QPoint &pos );
    void onObiaTaskUpdated( const sicnu::AlgorithmTaskInfo &info );
    void showAccuracyAssessment();
    void loadResultToMainMap();
    void runHierarchyConsolidation();
    void showClassifierConfigDialog();
    void onUncertaintySegmentDoubleClicked( int row, int col );

  private:
    void setupUi();
    void setupToolbar();
    void setupDocks();
    void setupMapCanvas();
    void updateSegmentTable();
    void updateSegmentTableRow( quint32 segId );
    void rebuildClassTable();
    void updateStatusLabel();
    void applySegmentationResult( const RsSegmentMap &segMap,
                                  bool usedOtb,
                                  QMap<quint32, RsSegmentFeatures::SegmentStat> stats );
    void applyHierarchyResult( RsObjectHierarchy hierarchy,
                               int activeLevel,
                               QMap<quint32, RsSegmentFeatures::SegmentStat> stats );
    void setActiveLevelMap( int level );
    void applyLevelFeaturesResult( int level, QMap<quint32, RsSegmentFeatures::SegmentStat> stats );
    QVector<int> allBandIndices() const;
    RsFeatureSelection featureSelection() const;
    void populateUncertaintyTable( const QMap<quint32, double> &uncertainties,
                                   const QMap<quint32, int> &classes );
    void clearClassificationEvidence();
    bool confirmTrainingLabelReset( const QString &action );
    void updateFeatureTreeAvailability();
    int currentClassifyLevel() const;
    void finishPendingUi();
    /// False when @a outputPath is not a readable raster. Callers must not
    /// treat that as a finished classification.
    bool loadClassifiedRaster( const QString &outputPath );

    /// Common Task Center submission of an operator job (single-flight gate
    /// is enforced by the callers via isBusy()).
    long submitOperatorTask( const QString &operatorId,
                             const Json::Value &params,
                             const QString &title );
    void watchProgressDialog( QProgressDialog *progress, long taskId );
    void pollIfAlreadyTerminal( long taskId );

    /// Session scratch directory for operator file outputs (label rasters,
    /// feature/label/uncertainty CSVs). Created lazily.
    QString scratchPath( const QString &fileName );
    /// Label raster path for a hierarchy level (or the flat segmentation).
    QString levelLabelsPath( int level ) const;

    // Map canvas + session workspace (not the main project catalog)
    QgsMapCanvas *mCanvas = nullptr;
    RsSessionMapWorkspace *m_sessionMap = nullptr;
    /// Non-owning; owned by session store after addLayer.
    QgsRasterLayer *mRasterLayer = nullptr;
    QgsRasterLayer *mClassifiedLayer = nullptr;

    // Segment data (active level surface)
    RsSegmentMap mSegMap;
    QMap<quint32, RsSegmentFeatures::SegmentStat> mSegStats;
    QMap<quint32, int> mSegmentLabels; // segmentId → classId (classify level)
    RsObjectHierarchy mHierarchy;
    QMap<int, QMap<quint32, RsSegmentFeatures::SegmentStat>> mHierarchyStats;
    int mActiveLevel = 0;
    int mClassifyLevel = 0; // default finest
    bool mHasHierarchy = false;
    QString mLastClassRasterPath;
    RsAccuracyAssessment::Result mLastAccuracy;
    bool mHasAccuracy = false;

    // Operator file outputs backing the session state (#663)
    std::unique_ptr<QTemporaryDir> m_scratch;
    QString m_segLabelsPath;                   // flat segmentation labels
    QString m_hierarchyFinePath;               // hierarchy level 0 labels
    QString m_hierarchyCoarsePath;             // hierarchy level 1 labels
    QString m_hierarchyParentsPath;            // fine→parent CSV
    // #2819: in-flight task outputs live under unique per-generation names
    // in these PENDING members and are adopted into the canonical members
    // above only after the user confirms the training-label reset. Before
    // this split, starting a segmentation overwrote the canonical paths
    // immediately, so choosing "keep old labels" at the confirmation left
    // the window pointing at the new rasters with the old segment ids —
    // classify/export silently disagreed with the display.
    QString m_pendingSegLabelsPath;
    QString m_pendingHierarchyFinePath;
    QString m_pendingHierarchyCoarsePath;
    QString m_pendingHierarchyParentsPath;
    int m_scratchSequence = 0;
    void adoptPendingScratch();
    void discardPendingScratch();
    QString m_pendingFeaturesCsv;              // features CSV being produced
    QString m_pendingUncertaintyCsv;           // entropy CSV being produced
    RsSegmentMap m_pendingSegMap;              // rehydrated during the chain
    bool m_pendingSegUsedOtb = false;
    int m_pendingFeaturesLevel = 0;
    RsObjectHierarchy m_pendingHierarchy;      // rehydrated during the build chain
    QMap<quint32, int> m_pendingRoiLabels;     // rs:obia_label merge input

    void rememberClassification( const QString &outputPath,
                                 const RsAccuracyAssessment::Result &accuracy );
    QHash<int, QString> classNameMap() const;

    /// Classifier choice + hyperparameters (schema defaults via the adapter).
    RsObiaOperatorAdapter::ClassifierOptions classifierOptions() const;

  public:
    struct ClassDef
    {
        int id;
        QString name;
        QColor color;
    };

  private:
    QVector<ClassDef> mClassDefs;
    int mCurrentClassId = 1;
    int mRfNumTrees = 100;
    int mRfMaxDepth = 10;
    int mRfMinSampleCount = 5;
    int mMlpHiddenLayerSize = 16;
    int mMlpMaxIter = 500;

    RsSegmentSelectTool *mSelectTool = nullptr;

    RsSegmentInfoDock *mInfoDock = nullptr;
    QDockWidget *mClassDock = nullptr;
    QTableWidget *mClassTable = nullptr;
    QDockWidget *mSegmentDock = nullptr;
    QTableView *mSegmentTable = nullptr;
    QDockWidget *mUncertaintyDock = nullptr;
    QTableWidget *mUncertaintyTable = nullptr;
    QDockWidget *mFeatureDock = nullptr;
    QTreeWidget *mFeatureTree = nullptr;

    QToolBar *mToolbar = nullptr;

    QString mRasterPath;
    int mBandCount = 0;
    int mSelectedClassRow = 0;
    /// Geotransform cached when the raster opens (#1805 F13): the segment
    /// tools used to GDALOpen the dataset on every map-tool activation just
    /// to copy the projection — a GUI-thread read per interaction. Falls
    /// back to the identity transform when the open fails.
    double mRasterGt[6] = { 0, 1, 0, 0, 0, 1 };

    PendingOp m_pendingOp = PendingOp::None;
    long m_pendingTaskId = -1;
    QProgressDialog *m_pendingProgress = nullptr;
    void pushWaitCursor();
    void popWaitCursor();
    void popAllWaitCursors();
    /// setOverrideCursor is a stack. A bool restore drops only the top
    /// cursor when a file-dialog nested loop pushes a second WaitCursor.
    int m_overrideCursorDepth = 0;

    // UI-16-F03 (#2310): task-completion rehydration reads whole label
    // rasters / feature CSVs. Doing that inside the GUI-thread slot froze
    // the UI for the duration of the heaviest IO in the chain. The reads
    // now run on a pool thread; the GUI thread only marshals the parsed
    // results and continues the chain.
    struct RehydrateResult
    {
        PendingOp op = PendingOp::None;
        bool ok = false;
        QString error;
        RsSegmentMap segMap;
        RsObjectHierarchy hierarchy;
        QMap<quint32, RsSegmentFeatures::SegmentStat> stats;
        bool usedOtb = false;
        quint64 generation = 0;
    };
    QFutureWatcher<RehydrateResult> *m_rehydrateWatcher = nullptr;
    quint64 m_rehydrateGeneration = 0;
    bool startRehydration( PendingOp op, bool usedOtb );
    void onRehydrateFinished();

    // White-box test seam (tests/test_obia_main_window.cpp): pending/confirmed
    // path bookkeeping and the rehydration watcher are private state the
    // contract suite inspects directly.
    friend struct RsObiaWindowTestAccess;
};
