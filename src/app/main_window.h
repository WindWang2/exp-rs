#pragma once

#include <QMainWindow>
#include <QFileSystemWatcher>
#include <QPointer>
#include <QLabel>
#include <QHBoxLayout>
#include <QCloseEvent>
#include <QSettings>
#include <QElapsedTimer>
#include <QMap>
#include <map>

// QGIS includes
#include <qgsmapcanvas.h>
#include <qgslayertreeview.h>
#include <qgslayertreemodel.h>
#include <qgsprojectionselectionwidget.h>
#include <qgsprocessingtoolboxtreeview.h>
#include <qgsmaptoolpan.h>
#include <qgsmaptoolzoom.h>
#include <qgsmaptoolidentify.h>
#include <qgsmapmouseevent.h>
#include <qgspointxy.h>
#include <qgsdockwidget.h>
#include <qgsmapoverviewcanvas.h>

#include "map_tools/measure_tool.h"
#include "qgis_app_facade.h" // SicnuEditLeaseCoordinator (W1b facade seam)

/// Register the shell static library's Qt resources (icons / help content).
/// The .qrc files live in sicnu_geo_rs_shell, so their RCC initializers are
/// dropped by the linker unless this function is referenced explicitly.
/// Called once at process start (main.cpp, before the first :/ access) and
/// again from QgisDesktopWindow's constructor so shell-only test binaries
/// get the same resources. The function-local static makes it idempotent.
void initShellResources();

class QDomDocument;
class QMenuBar;
class QSlider;
class QToolBar;
class QVBoxLayout;
class QStackedWidget;
class ActiveViewHost;
class QSplitter;
class SecondaryMapViewWidget;
class SecondaryMapSession;
class QPainter;

#include "display/qgis_display_manager.h"
#include "data/data_manager.h"
#include "app/workbench/mission_context.h"
#include "app/workbench/mission_runtime_store.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "session/autosave_writer.h" // ADR 0226 background sidecar publisher
class QTextBrowser;
class LayerTreeMenuProvider;
class QgsBrowserDockWidget;
class QgsBrowserGuiModel;
class SpectralProfileWidget;
class SpectralWorkbenchPanel;
class RsRoiSpectrumTool;
class QgsGeoreferencerMainWindow;
class QgsGeorefImageToMapWindow;
class QgsClassificationMainWindow;
namespace rs::app {
class GeorefDualWindow;
class ClassificationStudioWidget;
}
namespace sicnu::app::pipeline {
class Ir2PipelineDesignerDock;
}
namespace sicnu::app {
class ProjectContext;
}

class QgsAdvancedDigitizingDockWidget;
class QgsMessageBar;
class QgsMapToolSelect;
class QgsMapToolAddFeature;
class QgsMapToolMoveFeature;
class QgsMapToolRotateFeature;
class QgsMapToolScaleFeature;

namespace sicnu {

class RsEmptyStateWidget;
class DataManagerPanel;
namespace data {
class AssetId;
}
namespace app {
class ProjectContext;
}
}
class QgsMapToolOffsetCurve;
class QgsMapToolReshape;
class QgsMapToolSplitFeatures;
class QgsMapToolSplitParts;
class QgsMapToolSimplify;
class QgsMapToolReverseLine;
class QgsMapToolAddRing;
class QgsMapToolAddPart;
class QgsMapToolFillRing;
class QgsMapToolDeletePart;
class QgsMapToolDeleteRing;
class QgsMapToolTrimExtendFeature;
class QgsMapToolChamferFillet;
class QgsMapToolFeatureArray;
class QgsVertexTool;
class QgsFeatureAction;
class QgsClipboard;
class QgsAttributeTableDialog;
class QgsVectorLayer;
class RsMagicWandTool;
class SwipeMapTool;
class TaskPanelHost;
class WorkflowSessionController;
class RibbonController;
class RsJobPanel;

namespace sicnu::workflow::gui { class PipelineEditorDock; }

namespace Sicnu { class PythonScriptEditor; }

class SicnuAppInterface;

/**
 * \brief Custom identify tool that emits results as a signal.
 *
 * Overrides canvasReleaseEvent to call identify() and emit
 * identifyCompleted with the results list.
 */
class CustomIdentifyTool : public QgsMapToolIdentify
{
    Q_OBJECT

  public:
    explicit CustomIdentifyTool( QgsMapCanvas *canvas )
        : QgsMapToolIdentify( canvas )
    {
    }

    void canvasReleaseEvent( QgsMapMouseEvent *e ) override
    {
        m_lastClickedPoint = toMapCoordinates( e->pos() );
        const QPoint pos = e->position().toPoint();
        QList<QgsMapToolIdentify::IdentifyResult> results = identify( pos.x(), pos.y(), TopDownStopAtFirst );
        emit identifyCompleted( results );
    }

    QgsPointXY lastClickedPoint() const { return m_lastClickedPoint; }

  signals:
    void identifyCompleted( const QList<QgsMapToolIdentify::IdentifyResult> &results );

  private:
    QgsPointXY m_lastClickedPoint;
};

namespace sicnu::app {
class WorkspaceBrowserPanel;
class WorkbenchHost;
class ProcessingHistoryPanel;
class TemporalWorkbenchPanel;
class DatasetExperimentPanel;
class ExperimentStudioDock;
class ModelWorkbenchPanel;
class CartographyDock;
namespace agent_ops
{
class AgentOpsControlCenterDock;
} // namespace agent_ops
namespace va
{
class VaWorkbenchPanel;
class VaSelectionHub;
} // namespace va
class MissionTimelinePanel;
class ViewLinkController;
class VaLayerLinkController;
class RsOperatorCatalogPanel;
class SelectionContext;
class InspectorHost;
class CommandRegistry;
class CommandPalette;
class WorkbenchStateModel;
}

class ExprsPluginShellUi;

// Global-scope Qt/QGIS forwards (they were mistakenly declared inside
// sicnu::app above, creating sicnu::app::QAction — a different type).
class QAction;
class QgsMapTool;

namespace sicnu::app::session
{

/// UI3-02-F13 (ADR 0224, reading (b)): adaptive autosave backoff. A write
/// that finished over budget stretches the EFFECTIVE interval (doubles per
/// over-budget write, hard-capped so the effective interval stays ≤ 8× the
/// configured one and never below it); two consecutive in-budget writes
/// return to the configured value. The caller notifies the user whenever the
/// effective interval deviates from the configured one (and when it returns).
struct AutosaveBackoff
{
    /// Hard cap: the effective interval never exceeds 8 × configured.
    static constexpr int kCapFactor = 8;

    int factor = 1;
    int inBudgetStreak = 0;

    /// Effective autosave interval for a configured one (seconds). 0 = off
    /// stays off.
    int effectiveIntervalSec( int configuredIntervalSec ) const
    {
        if ( configuredIntervalSec <= 0 )
            return configuredIntervalSec;
        return configuredIntervalSec * factor;
    }

    /// Record one completed write. Returns true when the effective interval
    /// CHANGED (stretch or return) — the caller notifies the user.
    bool onWriteCompleted( qint64 elapsedMs, qint64 budgetMs )
    {
        if ( elapsedMs > budgetMs )
        {
            inBudgetStreak = 0;
            const int next = factor * 2 < kCapFactor ? factor * 2 : kCapFactor;
            const bool changed = next != factor;
            factor = next;
            return changed;
        }
        ++inBudgetStreak;
        if ( factor > 1 && inBudgetStreak >= 2 )
        {
            factor = 1;
            inBudgetStreak = 0;
            return true;
        }
        return false;
    }
};

} // namespace sicnu::app::session

class QgisDesktopWindow : public QMainWindow, public SicnuEditLeaseCoordinator
{
    Q_OBJECT

public:
    explicit QgisDesktopWindow(QWidget *parent = nullptr);
    ~QgisDesktopWindow() override;

    /** Recorded lab-run context for the open project (empty db path = no lab
     *  recording context; the cockpit capsule export then fails honestly).
     *  Single derivation lives in ensureLabRecordingForProject(); the setters
     *  are also called at project story boundaries (new/failed open) so the
     *  cockpit never sees a stale previous-project context. */
    QString labExperimentDbPath() const { return m_labExperimentDbPath; }
    QString labExperimentId() const { return m_labExperimentId; }
    QString labWorkspaceRoot() const { return m_labWorkspaceRoot; }
    void setLabRecordingContext(const QString &dbPath,
                                const QString &experimentId,
                                const QString &workspaceRoot);

    void setupUi();
    void setupMapCanvas();
    void initLayerTree();

    /**
     * Detached QMenuBar used only as an action/shortcut host.
     * Must NOT use QMainWindow::menuBar() after setMenuWidget(chrome) —
     * menuBar() recreates a QMenuBar and deletes the top chrome.
     */
    QMenuBar *appMenuBar();

    /**
     * Re-host every shortcut-bearing QAction of the window's subtree onto the
     * window itself. A QAction shortcut only fires while at least one of its
     * associated widgets is visible; the detached menubar stays hidden, so
     * without this every menu shortcut (Ctrl+N/O/S, Undo/Redo, Ctrl+Shift+P)
     * is dead. Actions keep their menu membership — this only adds the
     * window as a second host. Idempotent; call after menu/plugin changes.
     */
    void forwardActionShortcutsToWindow();

    /**
     * QGIS-style panel/toolbar visibility menu (checkable toggles).
     * Used by ribbon right-click and QMainWindow empty-area popup.
     * Caller owns the returned menu (prefer WA_DeleteOnClose + popup).
     */
    QMenu *createPopupMenu() override;

    QgsMapCanvas *mapCanvas() const { return m_mapCanvas; }
    QgsMapLayer *activeLayer();
    QList<QgsMapLayer*> selectedLayers();

    /// The project Data/Display authority this shell was constructed around
    /// (null when its creation failed at startup). Read-only view for
    /// surfaces that must observe governance/display state without owning it.
    sicnu::app::ProjectContext *projectContext() const { return m_projectContext.get(); }
    /// The live secondary map view session (null before the first open).
    SecondaryMapSession *secondaryMapSession() const { return m_secondaryMapSession; }
    /// The mission sidecar paths the out-of-process watcher currently arms
    /// (empty when disarmed). The binding — old project's sidecar vs. the
    /// current one — is the contract Save As must re-establish.
    QStringList watchedMissionSidecars() const
    {
        return m_missionSidecarWatcher ? m_missionSidecarWatcher->files()
                                       : QStringList();
    }

    /// Workbench 5.0 infrastructure (owned by the window, valid after setupUi).
    sicnu::app::WorkbenchHost *workbenchHost() const { return m_workbenchHost; }
    sicnu::app::SelectionContext *selectionContext() const { return m_selectionContext; }
    sicnu::app::CommandRegistry *commandRegistry() const { return m_commandRegistry; }
    /// Vector editing infrastructure accessors
    QAction *editingAction( const QString &name ) const;
    const QList<QAction *> &editingToolActions() const { return m_editingToolActions; }
    // R18-D R2 P3-2: direct surface for the MENU twins so tests can pin the
    // menu side itself (editingAction() prefers the toolbar action for the
    // 12 duplicated objectNames).
    const QList<QAction *> &menuDigitizingActions() const { return m_menuDigitizingActions; }
    /// Workbench 9.0 M1: explicit coarse-state model (phase/tool/task facts).
    sicnu::app::WorkbenchStateModel *workbenchState() const { return m_workbenchState; }
    /// Workbench 9.0 M2: registry workflow.* command handlers forward here.
    sicnu::workflow::gui::PipelineEditorDock *pipelineDock() const { return m_pipelineDock; }
    WorkflowSessionController *sessionController() const { return m_sessionController; }
    /// Workbench 9.0 M8: one registry command per rendered plugin menu
    /// contribution (id plugin.<pluginId>.<n>); availability follows the
    /// rendered action so unload/crash disables the command automatically.
    void registerPluginCommands( const QString &pluginId );

    /** Show one right-side workbench in the shared tab group instead of stacking docks. */
    void showRightWorkbenchDock( QDockWidget *dock );
    /** Workbench 7.0 panel surfaces (goal §C/D/E/F); registry commands call these. */
    void showUnifiedProcessingHistory();
    void showTemporalWorkbench();
    void showDatasetExperimentBench();
    void showExperimentExplorationStudio();
    void showModelBench();

    /** Workbench 10.0: cartography bridge surface (compose/preflight/repair/export). */
    void showCartographyDock();
    /** Workbench 10.0: Visual Analytics surface (typed charts + linked filtering). */
    void showVisualAnalyticsPanel();
    /** Linked Visual Analytics 11.0: the shell-owned process-level selection
     * hub (null until setupWorkbenchPanels ran; tests/facades may see null). */
    sicnu::app::va::VaSelectionHub *vaSelectionHub() const { return m_vaSelectionHub; }
    /** Linked Visual Analytics 11.0: N-view extent/cursor link authority. */
    sicnu::app::ViewLinkController *viewLinkController() const { return m_viewLinkController; }
    /** Linked Visual Analytics 11.0: cross-view layer visibility/opacity link. */
    sicnu::app::VaLayerLinkController *layerLinkController() const { return m_layerLinkController; }
    /** Workbench 10.0: rs: operator catalog (search/recent/favorites/modality). */
    void showOperatorCatalog();
    sicnu::app::CartographyDock *cartographyDock() const { return m_cartographyDock; }

    /// The panel/toolbar visibility menu (exprs plugin docks add their
    /// toggle actions here; used by ExprsPluginShellUi).
    QMenu *windowMenu() const { return m_windowMenu; }
    /**
     * Load a local raster/vector source through the project Data Context
     * (registers a Data Asset and adds a main-view Display Layer). Returns true
     * on success. Loading errors are reported through the UI shell.
     */
    Q_INVOKABLE bool loadDataLayer(const QString &filePath);

    // ── Session resilience (GOAL 02, session-resilience track) ───────────
    /// False in a SAFE MODE session: neither plugin system attempted to load.
    /// Test/diagnostic observable for the constructor's safe-mode gate.
    bool hasPluginHost() const { return m_pluginHost != nullptr; }
    /// The FACTORY shortcut of @p objectName — captured BEFORE the persisted
    /// overrides were applied at construction, so the shortcut editor's
    /// "restore default" reaches the build's real default (review #2 F-02).
    QKeySequence factoryShortcut( const QString &objectName ) const
    {
      return m_factoryShortcuts.value( objectName );
    }
    /// Writes the autosave sidecar for the CURRENT project now (public so a
    /// session can flush on demand; the poll tick calls the same method).
    /// Never modal: failures land in the notification center.
    /// ADR 0226: returns once the write is ACCEPTED — the sidecar publish
    /// runs on the AutosaveWriter worker (a busy writer merges instead of
    /// queueing); use autosaveWriteBusy()/waitForAutosaveWriteMs() to await
    /// completion.
    bool writeAutosaveSidecar();
    /// True while a background autosave publish is running (ADR 0226).
    bool autosaveWriteBusy() const;
    /// Waits up to @p timeoutMs for the in-flight autosave publish; on
    /// timeout the job is abandoned (nothing more publishes). True when idle
    /// on return. SOFT bound: the wait extends by the tail of a publish
    /// already holding the publish mutex (session/autosave_writer.h).
    bool waitForAutosaveWriteMs( int timeoutMs );
    /// The pre-change SYNCHRONOUS autosave write (ADR 0226): the close-flush
    /// timeout fallback and the equivalence baseline. Reproduces the file
    /// bytes the pre-background write produced (relative source paths, no
    /// staging), all on the calling thread.
    bool writeAutosaveSidecarSync();
    /// Drops the sidecar of @p projectPath and resets the cadence state.
    /// The single choke point for real-save, edit-discard, project switch
    /// and clean exit. ADR 0226: flushes the in-flight background publish
    /// for this project first (≤ 5 s; a close on a still-dirty project
    /// falls back to the synchronous write on timeout), then clears under
    /// the writer's publish lock so nothing can publish after the clear.
    void clearAutosaveSidecar( const QString &projectPath );
    /// F-05/F-06 session epoch. Bumped at story boundaries (open / new /
    /// successful Save As). Readers compare a stamp taken when work started.
    quint64 sessionEpoch() const { return m_sessionEpoch; }

  public slots:
    void addRasterLayer();
    void addVectorLayer();
    /// WP03 (R28-T04): batch import review over ImportPreflight/ImportSession
    /// (multi-file path); the single-file direct-open path is unchanged.
    void importLayerBatch( const QStringList &paths, bool raster );
    /// WP07 (R28-T04 A1): syncs the map-tool toolbar actions' checked
    /// states with the canvas's active tool (mapToolSet).
    void syncMapToolActionStates( QgsMapTool *activeTool );
    void newProject();
    void openProject();
    /**
     * Recent-projects menu and run-history jump. Same guards as
     * openProject() — workbench shutdown, then unsaved changes — then
     * openProjectFrom. Startup, recovery, and tests keep calling
     * openProjectFrom directly (no confirms).
     *
     * Returns false only when the open was attempted and failed, so the
     * jump can keep its failure status. A declined guard does not open
     * and returns true.
     */
    bool openProjectInteractive(const QString &filePath);
    void saveProject();
    void saveProjectAs();
    void importLayer();
    void openProductImportDialog(const QString &family);
    void browseStacCatalog();
    void newLayout();
    void exportLabReport();
    void undo();
    void redo();
    void cutFeatures();
    void copyFeatures();
    void pasteFeatures();
    void selectAll();
    void zoomIn();
    void zoomOut();
    void zoomFullExtent();
    void panMap();
    void identifyFeatures();
    void refreshMap();
    void layerProperties();
    void removeLayer();
    void zoomToLayer();
    void relocateDataSource();
    void about();
    void helpContents();
    void checkVersion();
    void loadSampleData();
    void showGuidedWorkflows();
    void showLabCockpit();
    void showTeachingAdmin();
    void options();
    void showProcessingToolbox();

    // Raster processing dialogs
    void openImageEnhancementPanel();
    void openBandMathDialog();
    void openSpectralIndexDialog();
    void openSpectralLibraryDialog();
    void activateRoiSpectrumTool();
    void openAtmosphericCorrectionDialog();
    void openQaMaskDialog();
    void openApplyMaskDialog();
    void openRadiometricCalibrationDialog();
    void openOrthorectificationDialog();
    void openMosaicDialog();
    void openTemporalAnalysisDialog();
    void openChangeDetectionDialog();
    void openPostClassificationDialog();

    // Enhancement dialogs (processing — write new raster)
    void openContrastStretchDialog();
    /** Display-only stretch (layer renderer / symbology), no export. */
    void openDisplayStretchPanel();
    void openSpatialFilterDialog();
    void openPcaDialog();
    void openBandRatioDialog();
    void openSpeckleFilterDialog();
    void openTerrainDialog();
    void openFusionDialog();

    // CRS preset dialog
    void openCrsPresetDialog();
    void setLayerCrsFromPreset();

    // Measurement tools
    void measureDistance();
    void measureArea();

    // Comparison tool
    void openComparisonDialog();
    void toggleSwipeTool();

    // Magic wand selection (UI3-03-F04): canvas click → background growth
    // → classification studio ROI.
    void activateMagicWandTool();

    // Batch processing
    void openBatchProcessingDialog();

    // Vector editing tools
    void toggleEditing();
    void saveEdits();
    void newVectorLayer();
    void addFeature();
    void moveFeature();
    void rotateFeature();
    void scaleFeature();
    void offsetCurve();
    void reshapeGeometry();
    void splitFeatures();
    void splitParts();
    void simplifyFeature();
    void reverseLine();
    void addRing();
    void addPart();
    void fillRing();
    void deletePart();
    void deleteRing();
    void trimExtendFeature();
    void chamferFillet();
    void featureArray();
    void vertexTool();
    void selectFeatures();
    void openAttributeTable();
    void deleteSelectedFeatures();

    // Image Registration — dual shells (I2I / I2M)
    void openGeoreferencer(); ///< Compatibility alias → openGeorefImageToImage()
    void openGeorefImageToImage();
    void openGeorefImageToMap();
    /** D14 dual-window geometric registration workbench (MissionContext-aware). */
    void openGeorefDualWindow();
    /** D15 classification / change studio widget (MissionContext-aware). */
    void openClassificationStudio();
    /** D17 IR 2.0 pipeline designer dock (production mount). */
    void showIr2PipelineDesigner();

    /// Live mission session aggregate (value; no QObject pointers).
    const sicnu::app::MissionContext &missionContext() const { return m_mission; }
    sicnu::app::MissionContext &missionContext() { return m_mission; }

    // ── Mission Runtime 13.0 — mission task space surface ────────────────
    /// Live mission runtime (context + timeline); reloaded from the single
    /// authority on project open and after every mission mutation.
    const sicnu::app::MissionRuntimeState &missionRuntime() const { return m_missionRuntime; }
    /// Reload the runtime from the authority and re-project the panel.
    void refreshMissionRuntime();
    void onMissionSidecarChanged( const QString &path );
    void armMissionSidecarWatcher();
    /// Show / raise the mission timeline dock.
    void showMissionTimelinePanel();
    /// Retry the selected mission task (same action the agent surface uses).
    void retrySelectedMissionTask();
    /// Resume the selected stale/canceled mission task (reconcile + retry).
    void resumeSelectedMissionTask();

    /// Publish a studio output into the mission and optionally load it as a layer.
    /// Returns the published Result ref (null if path empty).
    sicnu::app::WorkbenchObjectRef publishStudioResultToMission( const QString &path,
                                                                 const QString &displayName = {} );
    /** Show / raise the Data Manager catalog dock (left, tabified with Layers). */
    void showDataManagerPanel();
    /** Show / raise the AI Copilot dock (right). */
    void showAgentCopilot();

    // Classification (Phase 10A Task 10.2)
    void openClassificationWindow();

    // OBIA Classification (Phase 10B Task 10B.5)
    void openObiaWindow();

    // Multi-view shell (Wave D) — secondary Display View chrome
    void toggleSecondaryMapView( bool on );
    void openSecondaryMapView();
    void closeSecondaryMapView();
    /**
     * Open @p filePath through the one open transaction and render the
     * typed outcome — everything openProject() does after its file dialog,
     * testable without a modal dialog. Returns false on any failure stage.
     */
    bool openProjectFrom(const QString &filePath);
    /// Session resilience (GOAL 02 WP-C): the start page's 快速体检 entry —
    /// shows/raises the Data Doctor dock.
    void quickHealthCheckup();
    /**
     * Save As to @p filePath — everything saveProjectAs() does after its
     * file dialog: identity/store/mission-watcher rebind on success, roll
     * back to the prior identity on failure.
     */
    bool saveProjectAsTo(const QString &filePath);
    /**
     * #1747 save preflight: true when the SICNU project data cannot be
     * serialized (workspace downgrade would destroy governed state). Shows
     * the refusal to the user; the caller must abort the save so the file
     * on disk is never overwritten without its extension block.
     */
    bool refuseUnserializableProjectData();
    /** Linked Visual Analytics 11.0: registers any display view (main,
     * secondary, session) with the link controllers. Safe before setup. */
    void registerLinkedVisualView( sicnu::display::DisplayViewId viewId );
    void activateMainMapView();
    void activateSecondaryMapView();
    void syncMainLayersToSecondaryView();
    void toggleDualViewportSync( bool on );

    // Layer loading (public for template helper in main_window_processing.cpp)
    bool loadRasterLayer(const QString &filePath);
    bool loadVectorLayer(const QString &filePath);

    /** Place product toolbars under the ribbon (max two rows). */
    void layoutToolbarsUnderRibbon();

private slots:
    void onProjectRead(const QDomDocument &doc);
    void onProjectWrite(QDomDocument &doc);
    void onRenderComplete(QPainter *painter);
    void onLayerTreeClicked(const QModelIndex &index);
    void onLayerTreeDoubleClicked(const QModelIndex &index);
    void onCrsChanged(const QgsCoordinateReferenceSystem &crs);
    void onIdentifyResults(const QList<QgsMapToolIdentify::IdentifyResult> &results);
    void showCoordinates(const QgsPointXY &point);
    void updateScale();
    void updateExtents();
    void updateCrsDisplay();
    void setProjectCrs();
    /// Session resilience (GOAL 02): poll tick decimated into the configured
    /// autosave cadence (preferences/session/autosaveIntervalSec).
    void autosaveTick();

private:
    void reconcileMissionRuntimeAfterLayerChange();
    void syncMissionLayerDisplayNames();
    /**
     * Allocate the CommandRegistry and register the shell commands.
     * MUST run before setupMenu(): the menu builds registry-backed items
     * (project.new, map.pan, ...) through addCmd (#1031 F-1031-P0-registry —
     * the registry used to be created after the menus, null-dereferencing
     * on the first addCmd). Idempotent.
     */
    void setupCommandRegistry();
    void setupMenu();
    void setupToolbars();
    void setupDockWidgets();
    /// Create Data Manager dock after ProjectContext exists (needs DataManager*).
    void setupDataManagerPanel();
    /** WorkbenchHost / SelectionContext / CommandRegistry wiring (5.0). */
    void setupWorkbenchInfrastructure();
    void setupRibbonAndTaskPanel();
    void setupStatusBar();
    void setupConnections();
    void openWorkflowTool( const QString &definitionId );
    void refreshWorkflowLayerChoices();

    QgsLayerTreeGroup *findOrCreateGroup(const QString &name);
    QgsVectorLayer *currentVectorLayer();
    void updateEditingUI(QgsVectorLayer *vlayer);
    void showLayerProperties(QgsMapLayer *layer);
    void refreshCanvasLayers();
    void openProcessingAlgorithm(const QString &algorithmId);

    // Panel state persistence
    void savePanelState();
    void restorePanelState();
    void resetPanelLayout();
    /// Session resilience (GOAL 02): (re)registers the 会话 external
    /// Preferences page (defined in main_window_misc.cpp; the dialog
    /// consumes the cached page on open, so every construction re-registers).
    void registerSessionPreferencesPage();
    /** Hide chrome that duplicates the Ribbon + Task panel product shell. */
    void applyProductShellLayout();
    /** Window title reflects the current project file (or 未命名工程). */
    void updateWindowTitle();
    /** Re-query the governance panel after a project store open/reopen. */
    void refreshWorkspaceBrowser();

    // ── Session resilience (GOAL 02, session-resilience track) ───────────
    /// Arms the autosave poll timer (single owner; the real cadence lives in
    /// the preference so changes apply live).
    void startAutosaveTimer();
    /// Refreshes the pre-serialized crash-record payload (recent
    /// notifications ≤ 20 + recent tasks ≤ 20) on the session poll tick.
    void updateCrashPayload();
    /// Notification-center warning (source "autosave"), never a modal box.
    void notifyAutosaveIssue( const QString &detail );
    /// Charges a failed autosave attempt against the interval clock and the
    /// adaptive backoff (ADR 0224: the clock moves, the interval stretches,
    /// the stretch is announced). Shared by the background and sync paths.
    void chargeFailedAutosave( qint64 elapsedMs );

    bool confirmSaveEdits(QgsVectorLayer *vl);
    bool checkUnsavedChanges();
    /**
     * Workbench 7.0 (goal §A): confirm quitting / switching projects while
     * any registered bench is dirty or has in-flight compute, and while
     * TaskCenter still tracks non-terminal tasks. Cancellation routes through
     * each bench's requestCancel() and TaskCenter::cancelTask — nothing is
     * silently dropped. Returns false when the user aborts the operation.
     */
    bool confirmWorkbenchShutdown(const QString &actionTitle);
    /**
     * The story boundary shared by New Project and the open transaction:
     * the session is (about to be) empty, so the previous project's story
     * must not survive — lab recording stops, the recording context is
     * cleared, and the mission runtime/panel/sidecar watcher reset. Called
     * by newProject after a successful clear, and by openProjectSession's
     * onSessionEmptied hook (whether the read then succeeds or fails).
     */
    void resetSessionStoryState();
    /**
     * Acquire the exclusive Edit Lease for an Asset-backed vector layer.
     * This two-argument form overrides SicnuEditLeaseCoordinator (W1b): the
     * facade/attribute-table/map-tool editing paths call it through the
     * QgisApp seam, with the conflict-dialog flag controlling how a
     * conflicting session is reported (true = modal, the shell menu
     * contract; false = status bar only, used by the re-acquire paths so a
     * cross-commit-window conflict does not pop a dialog mid-save).
     */
    bool acquireEditLease(QgsVectorLayer *vlayer, bool showConflictWarning = true) override;
    /** Commit the Edit Lease (advances Asset Revision, refreshes other layers).
     *  Overrides SicnuEditLeaseCoordinator::commitEditLease (W1b). */
    void commitEditLease(QgsVectorLayer *vlayer) override;
    /** Release the Edit Lease without advancing the revision.
     *  Overrides SicnuEditLeaseCoordinator::rollbackEditLease (W1b). */
    void rollbackEditLease(QgsVectorLayer *vlayer) override;
    /** Drop a stored Edit Lease without touching the asset (layer removal). */
    void releaseEditLeaseForLayer(const QString &qgisLayerId);
    /** Set every Display Layer of an asset read-only except the edit owner. */
    void setAssetLayersReadOnly(const sicnu::data::AssetId &assetId,
                                QgsVectorLayer *exceptLayer, bool readOnly);
    void applyDarkPalette();
    /** Apply light/dark Canopy Lab theme (Fusion + QSS). */
    void applyUiTheme( const QString &theme );

    void updateCanvasEmptyState();
    void updateLayersEmptyState();
    /**
     * Render the consistent EMPTY session shell (New Project, or the open
     * transaction's ReadFailed rollback): canvas back to pan with no
     * layers, empty-state overlays, editing UI off, title and governance
     * panel re-projected from the emptied session.
     */
    void renderEmptySessionShell();

    // QGIS C++ components
    QgsMapCanvas *m_mapCanvas = nullptr;
    QStackedWidget *m_canvasStack = nullptr;
    sicnu::RsEmptyStateWidget *m_canvasEmptyState = nullptr;
    QgsLayerTreeView *m_layerTreeView = nullptr;
    QStackedWidget *m_layersStack = nullptr;
    sicnu::RsEmptyStateWidget *m_layersEmptyState = nullptr;
    QgsLayerTreeModel *m_layerTreeModel = nullptr;
    QWidget *m_mapCanvasContainer = nullptr;
    QSplitter *m_mapSplitter = nullptr;
    /// Secondary Display View lifecycle (widget + engine view id + pixel
    /// sync) as one session object; created lazily on first open.
    class SecondaryMapSession *m_secondaryMapSession = nullptr;
    /// Session windows registered as secondary Display Views (Wave E).
    sicnu::display::DisplayViewId m_classifyViewId;
    sicnu::display::DisplayViewId m_obiaViewId;
    sicnu::display::DisplayViewId m_georefI2ISrcViewId;
    sicnu::display::DisplayViewId m_georefI2IDstViewId;
    sicnu::display::DisplayViewId m_georefI2MSrcViewId;
    QAction *m_secondaryViewAction = nullptr;
    QAction *m_dualViewportSyncAction = nullptr;
    /// Session-scoped SpatialTool registrations (workbench:context,
    /// editing:state). The registry is process-wide and first-registration-
    /// wins; the tokens release the window's tools at teardown so a
    /// re-assembled shell registers fresh tools instead of silently reusing
    /// registrations whose guarded targets are long dead.
    sicnu::agent::spatial_tools::SpatialToolRegistry::RegistrationToken m_contextToolRegistration;
    sicnu::agent::spatial_tools::SpatialToolRegistry::RegistrationToken m_editToolRegistration;
    /// Linked Visual Analytics 11.0 (created with the workbench panels).
    sicnu::app::va::VaSelectionHub *m_vaSelectionHub = nullptr;
    sicnu::app::ViewLinkController *m_viewLinkController = nullptr;
    sicnu::app::VaLayerLinkController *m_layerLinkController = nullptr;
    QgsProjectionSelectionWidget *m_crsSelector = nullptr;
    LayerTreeMenuProvider *m_layerTreeMenuProvider = nullptr;
    QgsProcessingToolboxTreeView *m_toolboxView = nullptr;

    // Map tools
    QgsMapToolPan *m_panTool = nullptr;
    QgsMapToolZoom *m_zoomInTool = nullptr;
    QgsMapToolZoom *m_zoomOutTool = nullptr;
    CustomIdentifyTool *m_identifyTool = nullptr;
    QPointer<RsRoiSpectrumTool> m_roiSpectrumTool;
    MeasureTool *m_measureDistanceTool = nullptr;
    MeasureTool *m_measureAreaTool = nullptr;
    SwipeMapTool *m_swipeTool = nullptr;
    QPointer<RsMagicWandTool> m_magicWandTool = nullptr;

    // Vector editing map tools
    QgsMapToolSelect *m_selectTool = nullptr;
    QgsMapToolAddFeature *m_addFeatureTool = nullptr;
    QgsMapToolMoveFeature *m_moveFeatureTool = nullptr;
    QgsMapToolRotateFeature *m_rotateFeatureTool = nullptr;
    QgsMapToolScaleFeature *m_scaleFeatureTool = nullptr;
    QgsMapToolOffsetCurve *m_offsetCurveTool = nullptr;
    QgsMapToolReshape *m_reshapeTool = nullptr;
    QgsMapToolSplitFeatures *m_splitFeaturesTool = nullptr;
    QgsMapToolSplitParts *m_splitPartsTool = nullptr;
    QgsMapToolSimplify *m_simplifyTool = nullptr;
    QgsMapToolReverseLine *m_reverseLineTool = nullptr;
    QgsMapToolAddRing *m_addRingTool = nullptr;
    QgsMapToolAddPart *m_addPartTool = nullptr;
    QgsMapToolFillRing *m_fillRingTool = nullptr;
    QgsMapToolDeletePart *m_deletePartTool = nullptr;
    QgsMapToolDeleteRing *m_deleteRingTool = nullptr;
    QgsMapToolTrimExtendFeature *m_trimExtendTool = nullptr;
    QgsMapToolChamferFillet *m_chamferFilletTool = nullptr;
    QgsMapToolFeatureArray *m_featureArrayTool = nullptr;
    QgsVertexTool *m_vertexTool = nullptr;

    // Vector editing infrastructure
    QgsAdvancedDigitizingDockWidget *m_cadDock = nullptr;
    QgsMessageBar *m_messageBar = nullptr;
    QgsClipboard *m_clipboard = nullptr;
    QAction *m_toggleEditingAction = nullptr;
    // WP07 (R28-T04 A1): checkable, exclusive map-tool actions.
    QAction *m_panAction = nullptr;
    QAction *m_identifyAction = nullptr;
    QAction *m_measureDistanceAction = nullptr;
    QAction *m_measureAreaAction = nullptr;
    QAction *m_selectFeaturesMenuAction = nullptr;
    QAction *m_saveEditsAction = nullptr;
    QList<QAction *> m_editingToolActions;
    // R18-D: ALL Digitizing MENU commands (19: capture/node/move/rotate/
    // scale/offset/reverse/reshape/split-features/split-part/simplify/
    // add-ring/add-part/fill-ring/delete-part/delete-ring/trim-extend/
    // chamfer-fillet/feature-array) — registered in setupMenu, gated by the
    // same updateEditingUI contract as the toolbar twins. They used to sit
    // outside the gate entirely (enabled-but-will-fail).
    QList<QAction *> m_menuDigitizingActions;
    // R19-03: the Edit menu's own session commands (Cut/Paste/Delete
    // Selected) — same updateEditingUI contract as the digitizing twins.
    // They modify the edit buffer, so without a session they are
    // enabled-but-will-fail; they carry no geometry mask.
    QList<QAction *> m_editingSessionMenuActions;

    // Dock widgets
    QgsDockWidget *m_layersDock = nullptr;
    QgsBrowserDockWidget *m_browserDock = nullptr;
    QgsBrowserGuiModel *m_browserModel = nullptr;
    QgsDockWidget *m_processingDock = nullptr;
    QgsDockWidget *m_overviewDock = nullptr;
    QgsMapOverviewCanvas *m_overviewCanvas = nullptr;
    QgsDockWidget *m_identifyDock = nullptr;
    QgsDockWidget *m_spectralDock = nullptr;
    QgsDockWidget *m_histogramStretchDock = nullptr;
    QgsDockWidget *m_logDock = nullptr;
    RsJobPanel *m_jobPanel = nullptr;
    QgsDockWidget *m_workflowDock = nullptr;
    QgsDockWidget *m_labCockpitDock = nullptr;
    QString m_labExperimentDbPath, m_labExperimentId, m_labWorkspaceRoot;
    // Teacher Authoring Console (#teaching-admin; parallel-safe vs lab cockpit)
    QgsDockWidget *m_teachingAdminDock = nullptr;
    // AgentOps Control Center (R29-T03 WP09): the production session
    // driver's desktop face — run/resume/cancel/reconcile plus the
    // human-only repair-approval mint (the ONLY mint UI; #1733/#1760).
    // The dock class itself is a QDockWidget subclass.
    ::sicnu::app::agent_ops::AgentOpsControlCenterDock *m_agentOpsDock = nullptr;
    QDockWidget *m_dataDoctorDock = nullptr;
    QDockWidget *m_runtimeObservabilityDock = nullptr;
    QgsDockWidget *m_taskPanelDock = nullptr;
    QDockWidget *m_agentCopilotDock = nullptr;

    sicnu::DataManagerPanel *m_dataManagerPanel = nullptr;
    QDockWidget *m_workspaceBrowserDock = nullptr;
    sicnu::app::WorkspaceBrowserPanel *m_workspaceBrowserPanel = nullptr;
    TaskPanelHost *m_taskPanel = nullptr;
    WorkflowSessionController *m_sessionController = nullptr;
    sicnu::workflow::gui::PipelineEditorDock *m_pipelineDock = nullptr;
    RibbonController *m_ribbonController = nullptr;
    QWidget *m_ribbonBar = nullptr;
    QWidget *m_topChrome = nullptr;
    /** Host under ribbon for product toolbars (never QMainWindow top area). */
    QWidget *m_toolbarStrip = nullptr;
    class RsToolbarFlowHost *m_toolbarFlowHost = nullptr;
    /** Guard against re-entrant layout (show/hide syncs toggleViewAction → loop). */
    bool m_layoutingToolbarsUnderRibbon = false;
    QToolBar *m_mapToolsToolBar = nullptr;
    QToolBar *m_digitizeToolBar = nullptr;
    QMenuBar *m_hiddenMenuBar = nullptr;
    QMenu *m_windowMenu = nullptr;

    // Identify results display
    QTextBrowser *m_identifyResults = nullptr;

    /** Project dirty state, mirrored into the window title marker. */
    bool m_projectDirty = false;

    // Session resilience (GOAL 02)
    /** Autosave poll timer; cadence comes from the interval preference. */
    QTimer *m_autosaveTimer = nullptr;
    /// Epoch ms of the last successful autosave (0 = none yet this session).
    qint64 m_lastAutosaveMs = 0;
    /// UI3-02-F13 (ADR 0224): adaptive backoff applied on top of the
    /// configured interval after over-budget autosave writes.
    sicnu::app::session::AutosaveBackoff m_autosaveBackoff;
    /// objectName → factory sequence, snapshotted in the constructor BEFORE
    /// applyPersistedShortcuts() rewires the live actions.
    QMap<QString, QKeySequence> m_factoryShortcuts;
    /// Spam guard for the unserializable-project skip notification; reset on
    /// save/open so a state change re-notifies.
    bool m_autosavePreflightNotified = false;
    /// ADR 0226: background sidecar publisher (worker thread; the GUI thread
    /// stages bytes and reads typed results — see session/autosave_writer.h).
    sicnu::app::session::AutosaveWriter m_autosaveWriter;
    /// Set when a call found the writer busy: exactly one more write with the
    /// current state runs when the in-flight publish lands (merge, never a
    /// queue — ADR 0226).
    bool m_autosavePendingDirty = false;

    // Spectral profile display
    SpectralProfileWidget *m_spectralProfile = nullptr;

    // Histogram stretch display
    class HistogramStretchWidget *m_histogramStretch = nullptr;

    // Spectral Workbench 11 (endmember/table panel; independent dock)
    class SpectralWorkbenchPanel *m_spectralWorkbench = nullptr;
    QgsDockWidget *m_spectralWorkbenchDock = nullptr;

    // Status bar widgets (session meta)
    QLabel *m_readyLabel = nullptr;
    QLabel *m_coordinatesLabel = nullptr;
    QLabel *m_scaleLabel = nullptr;
    QLabel *m_layerStatusLabel = nullptr;
    QSlider *m_statusOpacitySlider = nullptr;
    QLabel *m_statusOpacityValue = nullptr;
    QLabel *m_renderTimeLabel = nullptr;
    QLabel *m_cacheLabel = nullptr;
    QElapsedTimer m_renderTimer;

    void syncStatusBarLayer( QgsMapLayer *layer = nullptr );
    void refreshStatusTaskSummary();

    // Image Registration windows (lazy-constructed singletons)
    QgsGeoreferencerMainWindow *m_georefI2I = nullptr;
    QgsGeorefImageToMapWindow *m_georefI2M = nullptr;
    rs::app::GeorefDualWindow *m_georefDual = nullptr;

    // Classification window (lazy-constructed) — Phase 10A Task 10.2
    QgsClassificationMainWindow *m_classifyWindow = nullptr;
    /// D15 studio shell hosted in a lightweight QMainWindow wrapper.
    QMainWindow *m_classificationStudioWindow = nullptr;
    rs::app::ClassificationStudioWidget *m_classificationStudio = nullptr;

    /// D17 IR 2.0 designer (production); separate from Engine 2.0 PipelineEditorDock.
    sicnu::app::pipeline::Ir2PipelineDesignerDock *m_ir2PipelineDock = nullptr;

    /// D18 mission session (persisted via sidecar + sicnuMissionContext XML on project save).
    sicnu::app::MissionContext m_mission;
    /// Mission Runtime 13.0 runtime (context + task space timeline).
    sicnu::app::MissionRuntimeState m_missionRuntime;
    /// Mission timeline dock (created lazily with the workbench infrastructure).
    sicnu::app::MissionTimelinePanel *m_missionPanel = nullptr;
    QFileSystemWatcher *m_missionSidecarWatcher = nullptr;

    // OBIA window (lazy-constructed) — Phase 10B Task 10B.5
    QMainWindow *m_obiaWindow = nullptr;

    std::unique_ptr<class MapToolManager> m_toolManager;
    std::unique_ptr<sicnu::app::ProjectContext> m_projectContext;
    std::unique_ptr<ActiveViewHost> m_activeViewHost;

    // R16-D T07 WP-1: held Edit Leases, keyed by QGIS layer id. The lease
    // must outlive acquireEditLease() or the RAII handle releases at return
    // and the one-editor-per-asset contract is inert (the second view then
    // "acquires" successfully and commits always fail with no_edit_lease).
    std::map<QString, sicnu::data::AssetLease> m_editLeases;
    // Prior read-only flags of sibling Display Layers, keyed first by Asset
    // id and then by QGIS layer id. Only layers this lease actually changed
    // are restored when the lease ends; a layer already read-only before the
    // session stays read-only.
    std::map<QString, std::map<QString, bool>> m_editLeasePriorReadOnly;

    // F-05/F-06 (ui-backend-state-parity-r4): session epoch for the async
    // landing policy. Bumped at every story boundary (open/new project,
    // successful Save As) so a task's late layer auto-load can be
    // recognized as belonging to a dead session and dropped with a trace
    // instead of landing in the context the shell has already left.
    quint64 m_sessionEpoch = 1;
    QMap<long, quint64> m_autoLoadTaskEpoch;

    // Workbench 5.0 (children of the window — destroyed with it)
    sicnu::app::WorkbenchHost *m_workbenchHost = nullptr;
    sicnu::app::SelectionContext *m_selectionContext = nullptr;
    sicnu::app::CommandRegistry *m_commandRegistry = nullptr;
    sicnu::app::WorkbenchStateModel *m_workbenchState = nullptr;
    sicnu::app::CommandPalette *m_commandPalette = nullptr;
    sicnu::app::InspectorHost *m_inspectorHost = nullptr;
    QDockWidget *m_inspectorDock = nullptr;
    class sicnu::app::ProcessingHistoryPanel *m_historyPanel = nullptr;
    class sicnu::app::TemporalWorkbenchPanel *m_temporalPanel = nullptr;
    class sicnu::app::DatasetExperimentPanel *m_datasetExperimentPanel = nullptr;
    class sicnu::app::ExperimentStudioDock *m_experimentStudioDock = nullptr;
    class sicnu::app::ModelWorkbenchPanel *m_modelPanel = nullptr;
    class sicnu::app::CartographyDock *m_cartographyDock = nullptr;
    sicnu::app::va::VaWorkbenchPanel *m_vaPanel = nullptr;
    class sicnu::app::RsOperatorCatalogPanel *m_operatorCatalogPanel = nullptr;

    // Declared before m_pluginHost so it is destroyed after it: the
    // plugin proxy (`PythonAppInterfaceProxy`) holds a raw `ActiveViewHost*`
    // and `ProjectContext*` passed through `m_appInterface`. Python plugin
    // teardown (`unloadAll`) spins a nested event loop while communicating
    // over IPC to close worker processes, so worker responses can still call
    // into `m_appInterface`. `m_appInterface` itself holds raw pointers to
    // `m_activeViewHost` and `m_projectContext`. Destroy `m_pluginHost` first
    // (unloading all plugins), then `m_appInterface`, then the view host and
    // project context.
    //
    // Note on construction: `m_appInterface` needs `m_activeViewHost` and
    // `m_projectContext`, which are created early in `setupUi()`, so
    // `m_appInterface` is instantiated lazily in `loadPlugins()`. `m_pluginHost`
    // needs `m_appInterface`, so `m_appInterface` is passed to `m_pluginHost`
    // when created. `m_appInterface` holds a raw `this` pointer to the main
    // window; `m_pluginHost` is owned by `this`. `m_pluginHost` outlives
    // `m_appInterface` on destruction if declarations are in order, BUT
    // `unloadAll()` is called in the destructor before `m_appInterface` is
    // destroyed to ensure workers drop their proxies before `m_appInterface`
    // dies.
    //
    // `m_appInterface` comes BEFORE `m_pluginHost` in declaration order so
    // C++ member destruction order (reverse declaration) destroys
    // `m_pluginHost` first, THEN `m_appInterface`.
#ifdef SICNU_EMBED_PYTHON
    std::unique_ptr<SicnuAppInterface> m_appInterface;
#endif

    std::unique_ptr<class PluginHost> m_pluginHost;
    /// exprs UI reverse-ownership sink (issue #747): owns the shell side of
    /// plugin dock/menu/settings attachments; lives as long as the window.
    ExprsPluginShellUi *m_exprsShellUi = nullptr;

    // Lazy-loaded modules
#ifdef SICNU_EMBED_PYTHON
    QPointer<class SicnuPythonConsole> m_pythonConsole;
    class QgsDockWidget *m_pythonDock = nullptr;
    QPointer<Sicnu::PythonScriptEditor> m_pythonScriptEditor;
    class QgsDockWidget *m_pythonScriptEditorDock = nullptr;
#endif

    friend class LayerTreeMenuProvider;

protected:
    void closeEvent(QCloseEvent *event) override;
};

namespace sicnu::app::session
{
/// Reads preferences/session/autosaveIntervalSec with the documented clamps
/// (30–600 s; 0 = off; default 120). Defined in main_window.cpp; shared by
/// the autosave tick and the Preferences session page.
int desktopAutosaveIntervalSec();
} // namespace sicnu::app::session
