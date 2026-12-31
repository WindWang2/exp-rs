/***************************************************************************
 * selection_snapshot.h — the selection-projection contract the help layer
 * programs against (sunk declaration, standing-gates-green track)
 *
 * SelectionContextSnapshot and the ContextRules declarations used to live in
 * app/workbench/selection_context.h (app_shell). The help layer (app_help)
 * consumed them via six upward app_help → app_shell #includes, the exact
 * leak class the module-includes gate exists to prevent. The pure value and
 * rule DECLARATIONS move here — to the Qt-free help module that app_help
 * already declares and the agent module (which compiles mission_stage.cpp)
 * already declares; the live SelectionContext aggregator and every rule
 * IMPLEMENTATION stay in app_shell (selection_context.cpp / object_identity.cpp),
 * reached through object injection or the pre-existing implicit executable
 * link — no new link edge. Names keep their historical namespace
 * (sicnu::app) and spelling so every consumer compiles unchanged;
 * selection_context.h includes this header and re-exposes the names.
 ***************************************************************************/
#pragma once

#include "help/mission_task_status.h"

#include <QList>
#include <QMetaType>
#include <QString>
#include <QStringList>
#include <QVector>

class QgsMapLayer;
class QgsVectorLayer;
class QgsRasterLayer;

namespace sicnu::app
{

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
/// Declarations only here: the implementations stay in app_shell
/// (selection_context.cpp, object_identity.cpp).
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

} // namespace sicnu::app

Q_DECLARE_METATYPE( sicnu::app::SelectionContextSnapshot )
