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
#include "help/selection_snapshot.h" // SelectionContextSnapshot + ContextRules declarations (sunk)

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

// SelectionContextSnapshot and the ContextRules declarations live in
// help/selection_snapshot.h (sunk declaration, included above) — the help
// layer consumes that contract without an upward app_shell include. The live
// aggregator below and every rule implementation stay here.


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

