/***************************************************************************
 * selection_context.h — Professional Workbench 5.0 unified selection context
 *
 * One projection of "what is the user operating on right now", aggregated
 * from the authoritative sources (QGIS layer tree + canvas current layer,
 * Data Manager catalog selection, governance Results selection, active
 * workbench). The context never copies business state: every field is a
 * re-queryable projection; availability rules live in ContextRules as pure
 * functions so command enablement is testable without widgets.
 *
 * Change notification is coalesced on a short debounce so bursty updates
 * (layer tree rebuilds, catalog refresh storms) cost one refresh, not N.
 ***************************************************************************/
#pragma once

#include "app/workbench/mission_stage.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <functional>

class QTimer;
class QgsMapCanvas;
class QgsLayerTreeView;
class QgsMapLayer;
class QgsVectorLayer;
class QgsRasterLayer;

namespace sicnu::app
{

class WorkbenchHost;

/// Immutable projection value. Pointers are borrowed from the authoritative
/// owners (QGIS project / Data Manager); consumers must not keep them across
/// event-loop turns — re-query the context instead.
struct SelectionContextSnapshot
{
    QString workbenchId;                 ///< active workbench id (empty = none)
    QgsMapLayer *activeLayer = nullptr;  ///< canvas current layer (authoritative)
    QList<QgsMapLayer *> selectedLayers; ///< layer-tree selection (contains active)
    bool hasRaster = false;
    bool hasVector = false;
    bool hasRemoteMap = false;
    /// SAR-specific tooling hint. Conservative heuristic (product tokens in the
    /// source path / layer name) unless setSarPredicate() overrides it.
    bool hasSar = false;
    bool hasTemporal = false;
    bool hasBroken = false;              ///< any selected layer invalid/missing
    bool activeEditable = false;         ///< vector edit session open
    bool activeModified = false;
    QStringList selectedAssetIds;        ///< Data Manager catalog selection
    QStringList selectedResultIds;       ///< governance Results selection
    /// Workbench 10.0 unified object selection (same push-style sources as
    /// above; ids are the owning stores' authoritative ids — see
    /// object_identity.h).
    QStringList selectedDatasetIds;      ///< DatasetStore dataset ids
    QStringList selectedExperimentIds;   ///< ExperimentStore run ids
    QStringList selectedModelIds;        ///< ModelCatalog model names
    QStringList selectedWorkflowRunIds;  ///< WorkflowRunCoordinator run ids
    int layerCount = 0;                  ///< total layers on the active view
    /// Workbench 8.0: true while any non-terminal TaskCenter task exists
    /// (injected predicate — the pure layer never touches TaskCenter).
    bool hasInFlightTask = false;
    /// Mission Runtime 13.0: the mission timeline's selected task (id only —
    /// the panel pushes it; the pure layer never owns mission state).
    QString selectedMissionTaskId;
    MissionTaskStatus selectedMissionTaskStatus = MissionTaskStatus::Pending;
    bool hasMissionTaskSelection = false;
    /// Explainable Workflow (RS14-15): the IR 2.0 designer canvas's selected
    /// node (id only — the canvas pushes it; the pure layer never owns
    /// pipeline state).
    QString selectedPipelineNodeId;

    bool hasLayerSelection() const { return activeLayer || !selectedLayers.isEmpty(); }
    bool hasGovernanceSelection() const
    {
        return !selectedAssetIds.isEmpty() || !selectedResultIds.isEmpty();
    }
    /// True when any catalog/domain object (beyond layers) is selected.
    bool hasObjectSelection() const
    {
        return hasGovernanceSelection() || !selectedDatasetIds.isEmpty()
               || !selectedExperimentIds.isEmpty() || !selectedModelIds.isEmpty()
               || !selectedWorkflowRunIds.isEmpty();
    }
    /// True when the mission timeline has a selected task.
    bool hasMissionTask() const { return hasMissionTaskSelection; }
    /// RS14-15: true when the IR 2.0 canvas has a selected node.
    bool hasPipelineNodeSelection() const { return !selectedPipelineNodeId.isEmpty(); }
    /// The first selected vector layer, for edit-oriented commands.
    QgsVectorLayer *firstVectorLayer() const;
    /// The first selected raster layer, for band/style oriented commands.
    QgsRasterLayer *firstRasterLayer() const;
};

/// Pure availability rules — no widget access, fully unit-testable.
namespace ContextRules
{
/// One requirement row a command's availability derives from: a stable
/// machine code, the translatable user-facing label and the predicate result.
/// requirementFacts() is the SINGLE derivation — unavailabilityReason() and
/// the help layer's availability facts both project it, so the reason text
/// and the structured facts can never drift apart.
struct RequirementFact
{
    QString code;
    QString label;
    bool satisfied = false;
};
QVector<RequirementFact> requirementFacts( const SelectionContextSnapshot &s,
                                           const QString &commandId );

/// Structured projection of the facts availability derives from (Milestone E).
/// Help/Hint surfaces consume these instead of re-deriving context state, and
/// unavailabilityReason() is expressed over exactly these facts so a disabled
/// command always has a deterministic explanation.
struct ContextFacts
{
    QString workbenchId;      ///< active workbench (empty = none)
    bool hasLayerSelection = false;
    bool hasRaster = false;
    bool hasVector = false;
    bool hasSar = false;
    bool editable = false;    ///< a selected vector CAN start an edit session
    bool editing = false;     ///< an edit session is open
    bool hasGovernanceResult = false;
    bool hasGovernanceAsset = false;
    bool hasBrokenLayer = false;
    bool hasInFlightTask = false; ///< a TaskCenter task is queued/running
    /// Workbench 10.0 unified object selection facts.
    bool hasExperiment = false;
    bool hasDataset = false;
    bool hasModel = false;
    bool hasWorkflowRun = false;
};
ContextFacts prerequisiteFacts( const SelectionContextSnapshot &s );

/// Any raster (or multi-raster selection) selected → band tools, style,
/// histogram, statistics, processing, classification entry points.
bool rasterSelected( const SelectionContextSnapshot &s );
/// Any vector selected → attributes, geometry tools, vector style.
bool vectorSelected( const SelectionContextSnapshot &s );
/// Vector with an open edit session → save-edits / digitizing commands.
bool editingActive( const SelectionContextSnapshot &s );
/// A vector that *can* start an edit session (toggle-edit availability).
bool editingAvailable( const SelectionContextSnapshot &s );
/// SAR raster selected → SAR-specific tool group.
bool sarSelected( const SelectionContextSnapshot &s );
/// Any map layer selected (generic layer commands: zoom, remove, properties).
bool layerSelected( const SelectionContextSnapshot &s );
/// The active view carries at least one layer (no selection needed) — the
/// cartography.* family drafts from canvas order, not from the selection.
bool hasMapLayers( const SelectionContextSnapshot &s );
/// A governed result row is selected in the workspace browser.
bool resultSelected( const SelectionContextSnapshot &s );
/// A governed asset row is selected in the data manager.
bool assetSelected( const SelectionContextSnapshot &s );
/// Workbench 10.0 object-selection predicates (experiment/dataset/model/
/// workflow-run selection lists non-empty).
bool experimentSelected( const SelectionContextSnapshot &s );
bool datasetSelected( const SelectionContextSnapshot &s );
bool modelSelected( const SelectionContextSnapshot &s );
bool workflowRunSelected( const SelectionContextSnapshot &s );
/// Mission Runtime 13.0: the mission timeline's selected task (id only).
bool missionTaskSelected( const SelectionContextSnapshot &s );
/// The selected mission task can be retried (failed / canceled).
bool missionTaskRetryable( const SelectionContextSnapshot &s );
/// The selected mission task can be resumed (stale / canceled).
bool missionTaskResumable( const SelectionContextSnapshot &s );
/// Stable wire ids of the currently selected/active layers (QgsMapLayer::id),
/// selection order with the active layer first. Bounded by the selection.
QStringList selectedLayerIds( const SelectionContextSnapshot &s );
/// Human-readable reason a command is unavailable (palette / tooltips).
QString unavailabilityReason( const SelectionContextSnapshot &s, const QString &commandId );

/// Workbench 8.0: deterministic "what should I do next" projection — a
/// stable command id (empty when nothing applies) plus human text. Priority
/// order: active edit session → selected raster → selected editable vector
/// → temporal data → in-flight task → empty workspace. Only registered
/// shell commands are suggested; broken-layer and governance-selection
/// facts stay in ContextFacts (no relocate/open commands exist in the
/// registry yet). Pure; fully unit-testable.
struct NextAction
{
    QString commandId; ///< registry command id ("run.processing"); empty = none
    QString text;      ///< user-facing suggestion (中文)
};
NextAction suggestedNextAction( const SelectionContextSnapshot &s );
} // namespace ContextRules

/**
 * Aggregates authoritative selection sources into SelectionContextSnapshot
 * values. Attach the live sources once during shell setup; the context then
 * keeps itself current and re-broadcasts a coalesced `changed` signal.
 *
 * The context owns no business state and never reaches into another panel's
 * widgets: panels expose their own selection signals, this class only
 * subscribes.
 */
class SelectionContext : public QObject
{
    Q_OBJECT
  public:
    explicit SelectionContext( QObject *parent = nullptr );

    void attachCanvas( QgsMapCanvas *canvas );
    void attachLayerTree( QgsLayerTreeView *tree );
    void attachWorkbenchHost( WorkbenchHost *host );

    /// Push-style catalog/governance selection updates (the shell connects
    /// panel signals to these — the context never includes panel types).
    void notifyAssetSelection( const QStringList &assetIds );
    void notifyGovernanceSelection( const QStringList &entityIds );
    /// Workbench 10.0: dataset / experiment-run / model / workflow-run
    /// selection pushes (same contract as the two above).
    void notifyDatasetSelection( const QStringList &datasetIds );
    void notifyExperimentSelection( const QStringList &runIds );
    void notifyModelSelection( const QStringList &modelNames );
    void notifyWorkflowSelection( const QStringList &runIds );
    /// Mission Runtime 13.0: the mission panel's task selection push (id and
    /// status only). An empty id clears the selection.
    void notifyMissionTaskSelection( const QString &taskId, MissionTaskStatus status );
    /// RS14-15: the IR 2.0 canvas's node selection push. An empty id clears.
    void notifyPipelineNodeSelection( const QString &nodeId );

    /// Override the conservative SAR heuristic (product-token match).
    using SarPredicate = std::function<bool( QgsMapLayer * )>;
    void setSarPredicate( SarPredicate predicate );

    /// Workbench 8.0: inject "is a TaskCenter task in flight" — the shell
    /// binds this to TaskCenter::allTasks() so the pure layer stays free of
    /// processing types. No predicate = false (headless default).
    using InFlightPredicate = std::function<bool()>;
    void setInFlightTaskPredicate( InFlightPredicate predicate );

    /// Last computed projection (recomputed lazily on first query).
    SelectionContextSnapshot snapshot() const;

    /// Immediate recompute + broadcast (tests / forced refresh).
    void refreshNow();

    /// Coalesced (≤150 ms) recompute request. R18-D: public so the shell can
    /// forward lifecycle events that are not selection/canvas inputs — e.g.
    /// TaskCenter taskAdded/taskUpdated, which flip the injected
    /// hasInFlightTask fact; without a refresh trigger the fact stayed
    /// idle-stale until the user happened to touch a layer.
    void scheduleRefresh();

  signals:
    /// Coalesced (≤150 ms) re-projection of every attached source.
    void changed( const sicnu::app::SelectionContextSnapshot &snapshot );

  private:
    SelectionContextSnapshot computeSnapshot() const;
    /// #778: record one doomed layer (tombstone + cached-projection purge)
    /// without re-broadcasting. Returns false for a null layer. The batch
    /// layersWillBeRemoved path calls this per layer and refreshes ONCE.
    bool tombstoneLayer( QgsMapLayer *layer );
    /// #778: a layer announced its removal — purge it from every cached
    /// projection immediately and re-broadcast so consumers never observe the
    /// doomed pointer.
    void handleLayerWillBeRemoved( QgsMapLayer *layer );

    QTimer *m_debounce = nullptr;
    QPointer<WorkbenchHost> m_workbenchHost;
    QPointer<QgsMapCanvas> m_canvas;
    QPointer<QgsLayerTreeView> m_layerTree;
    SarPredicate m_sarPredicate;
    InFlightPredicate m_inFlightPredicate;
    mutable SelectionContextSnapshot m_cached;
    /// #778: liveness mirror of the cached layer pointers — a null entry means
    /// the layer object died without (or before) a removal signal, and the
    /// cache must be recomputed before it is handed out again.
    mutable QList<QPointer<QgsMapLayer>> m_cachedLayerGuard;
    /// #778: layers that announced layerWillBeRemoved and must stay invisible
    /// to snapshots even though they may briefly still be reachable from the
    /// canvas / layer tree while they die. The guard tracks the doomed object;
    /// raw is kept so a canvas still reporting the (now destroyed) pointer as
    /// its current layer keeps the entry filtering instead of resurrecting a
    /// dangling pointer.
    struct DyingLayer
    {
        QPointer<QgsMapLayer> guard;
        QgsMapLayer *raw = nullptr;
        QString id; ///< layer id — distinguishes a new layer reusing the address
    };
    QList<DyingLayer> m_dyingLayers;
    mutable bool m_cacheValid = false;
    QStringList m_selectedAssetIds;
    QStringList m_selectedResultIds;
    QStringList m_selectedDatasetIds;
    QStringList m_selectedExperimentIds;
    QStringList m_selectedModelIds;
    QStringList m_selectedWorkflowRunIds;
    /// Mission Runtime 13.0: the mission panel's selected task (id + status).
    QString m_missionTaskId;
    MissionTaskStatus m_missionTaskStatus = MissionTaskStatus::Pending;
    /// RS14-15: the IR 2.0 canvas's selected node id (empty = none).
    QString m_selectedPipelineNodeId;
};

} // namespace sicnu::app

Q_DECLARE_METATYPE( sicnu::app::SelectionContextSnapshot )
